/* Sockets on GLOS's NET (include/glos/net.h; M10 step B; API 2.0). A socket is a
 * DOS file descriptor (the NUL device's, from __FSEXT_alloc_fd) with this
 * file's function behind it, so DJGPP's read, write, close, fcntl and select
 * reach GLOS's connection.
 *
 * A datagram socket (SOCK_DGRAM, API 2.2) is GLOS's datagram port, made at bind() or, with a port of GLOS's
 * choosing, at the first call that needs one.
 *
 * (2026-12-17, the DOS ports' net play: DOS-Ports' asks) A stream socket also listens: bind() keeps its port,
 * listen() makes GLOS's listening port (NET LISTEN; backlog 1 to 8), accept() takes the next connection as a new
 * socket (NET ACCEPT; at once if non-blocking, EAGAIN when none). ioctl() on a socket (DJGPP routes it here,
 * __FSEXT_ioctl) and ioctlsocket(): FIONBIO sets non-blocking, FIONREAD says the bytes waiting (a listening socket:
 * 0; a datagram socket: the next datagram's size, as Linux has it: libglos takes it to measure, and the next read
 * has it first; 0 if none waits).
 * recvfrom() takes datagrams up to GLOS_NET_DATAGRAM_IN_MAX (16376: IP fragments reassembled); sendto() sends
 * GLOS_NET_DATAGRAM_MAX (1472) at most.
 * gethostname(): GLOS's name on the network (NET STATE's host, as HOST.local answers). */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <io.h>
#include <unistd.h>
#include <sys/fsext.h>
#include <sys/ioctl.h>

#include <glos/glos.h>
#include <glos/net.h>

#undef fcntl                            /* (DJGPP's, below) */

#define CONNECT_MS 60000u               /* a blocking connect's time, unless SO_SNDTIMEO gives one */

struct sk {
    glos_handle id;                     /* GLOS's connection, 0 before connect() */
    int nonblock;
    int err;                            /* SO_ERROR: a non-blocking connect's failure */
    int nagle;                          /* TCP_NODELAY set to 0 before connect() */
    int rd_shut;
    unsigned rcv_ms, snd_ms;            /* 0xFFFFFFFF: for ever */
    struct sockaddr_in peer;
    int dgram;                          /* SOCK_DGRAM: id is a datagram port, 0 before bind() or the first use */
    int connected;                      /* ... with a peer set by connect() */
    int bcast, reuse;                   /* SO_BROADCAST, SO_REUSEADDR */
    int listening;                      /* a stream socket after listen(): id is GLOS's listening port */
    unsigned bound;                     /* a stream socket's port from bind() (0: none; 0xFFFF0000: any) */
    unsigned char *stash;               /* (a datagram socket) the next datagram, taken for FIONREAD to measure (malloc'd
                                           at the first; GLOS_NET_DATAGRAM_IN_MAX bytes) */
    int stashed, stash_n;               /* ... one is there; its length */
    unsigned stash_addr, stash_port;    /* ... and whence */
    unsigned char *held;                /* (a stream socket, 2026-12-18) bytes taken for MSG_PEEK, not yet read: the next
                                           recv's first (malloc'd at the first peek; PEEK_MAX bytes) */
    int held_n;
};

#define PEEK_MAX 16384                  /* (NFS II's EA reader peeks 2, then a message of at most 1028) */

int h_errno;

static int fail(int e)
{
    errno = e;
    return -1;
}

/* GLOS's error as an errno value. */
static int err_of(int g)
{
    switch (g) {
    case 0:
    case -1:                                    /* (no GLOS) */
        return ENOSYS;
    case GLOS_E_NET_DOWN:
        return ENETDOWN;
    case GLOS_E_NET_TIMEOUT:
        return ETIMEDOUT;
    case GLOS_E_NET_REFUSED:
        return ECONNREFUSED;
    case GLOS_E_NET_RESET:
        return ECONNRESET;
    case GLOS_E_MEMORY:
        return ENOBUFS;
    case GLOS_E_NOT_APP:
        return ENOSYS;
    default:
        return EINVAL;
    }
}

static struct sk *sk_of(int fd);
static int sk_ioctl(struct sk *k, int cmd, int *arg);

/* A datagram socket's port, made if it has none yet: 0, or -1 with errno. */
static int dg_open(struct sk *k, unsigned port)
{
    if (k->id)
        return 0;
    k->id = glos_net_datagram(port, (k->bcast ? GLOS_NETF_BROADCAST : 0) | (k->reuse ? GLOS_NETF_REUSE : 0));
    if (!k->id)
        return fail(glos_error() == GLOS_E_NET_REFUSED ? EADDRINUSE : glos_error() == GLOS_E_FUNCTION ? EPROTONOSUPPORT
                    : err_of(glos_error()));
    return 0;
}

static int dg_send(struct sk *k, const void *buf, size_t n, int dontwait, const struct sockaddr_in *to)
{
    int r;
    if (!to && !k->connected)
        return fail(EDESTADDRREQ);
    if (!to)
        to = &k->peer;
    if (to->sin_family != AF_INET)
        return fail(EAFNOSUPPORT);
    if (n > GLOS_NET_DATAGRAM_MAX)
        return fail(EMSGSIZE);
    if (dg_open(k, 0) != 0)
        return -1;
    r = glos_net_sendto(k->id, buf, (unsigned)n, k->nonblock || dontwait ? 0 : k->snd_ms,
                        (unsigned)to->sin_addr.s_addr, ntohs(to->sin_port));
    if (r < 0)
        return fail(-r == GLOS_E_NET_TIMEOUT ? EAGAIN : -r == GLOS_E_REFUSED ? EACCES : err_of(-r));
    return (int)n;
}

static int dg_from(int r, unsigned length, int flags, unsigned addr, unsigned port, struct sockaddr_in *from);
static int dg_take(struct sk *k, unsigned ms);

/* The next datagram (a connected socket: the next from its peer; others are dropped, as BSD does). One FIONREAD
   took into the stash first. */
static int dg_recv(struct sk *k, void *buf, size_t n, int flags, struct sockaddr_in *from)
{
    unsigned addr = 0, port = 0, length = 0;
    int r;
    if (dg_open(k, 0) != 0)
        return -1;
    if ((flags & MSG_PEEK) && dg_take(k, k->nonblock || (flags & MSG_DONTWAIT) ? 0 : k->rcv_ms) < 0)
        return -1;                              /* (2026-12-18: a peek's datagram, kept in the stash) */
    if (k->stashed) {
        r = k->stash_n < (int)n ? k->stash_n : (int)n;
        memcpy(buf, k->stash, (size_t)r);
        addr = k->stash_addr, port = k->stash_port, length = (unsigned)k->stash_n;
        k->stashed = (flags & MSG_PEEK) != 0;   /* (a peek leaves it there) */
    } else do {
        r = glos_net_recvfrom(k->id, buf, (unsigned)n, k->nonblock || (flags & MSG_DONTWAIT) ? 0 : k->rcv_ms,
                              &addr, &port, &length);
        if (r < 0)
            return fail(-r == GLOS_E_NET_TIMEOUT ? EAGAIN : err_of(-r));
    } while (k->connected && (addr != (unsigned)k->peer.sin_addr.s_addr || port != ntohs(k->peer.sin_port)));
    return dg_from(r, length, flags, addr, port, from);
}

/* (2026-12-18) FIONREAD on a datagram socket: the next datagram's size, as Linux says it (DOS-Ports: NFS II's EA code
   reads that many; Winsock's all-pending is never less than the next, but one read takes one datagram). Taken into
   the socket's stash to be measured: the next recv, recvfrom or select has it first. 0 if none waits (or no memory
   for the stash). */
/* The next datagram into the stash (ms: how long to wait for one): its length, or -1 (errno: EAGAIN, none came). */
static int dg_take(struct sk *k, unsigned ms)
{
    unsigned addr = 0, port = 0, length = 0;
    int r;
    if (k->stashed)
        return k->stash_n;
    if (!k->stash && !(k->stash = malloc(GLOS_NET_DATAGRAM_IN_MAX)))
        return fail(ENOMEM);
    do {
        r = glos_net_recvfrom(k->id, k->stash, GLOS_NET_DATAGRAM_IN_MAX, ms, &addr, &port, &length);
        if (r < 0)
            return fail(-r == GLOS_E_NET_TIMEOUT ? EAGAIN : err_of(-r));
    } while (k->connected && (addr != (unsigned)k->peer.sin_addr.s_addr || port != ntohs(k->peer.sin_port)));
    k->stashed = 1, k->stash_n = r, k->stash_addr = addr, k->stash_port = port;
    return r;
}

static int dg_peek(struct sk *k)
{
    int r = k->id ? dg_take(k, 0) : 0;
    return r < 0 ? 0 : r;
}

static int dg_from(int r, unsigned length, int flags, unsigned addr, unsigned port, struct sockaddr_in *from)
{
    if (from) {
        memset(from, 0, sizeof *from);
        from->sin_family = AF_INET;
        from->sin_port = htons((unsigned short)port);
        from->sin_addr.s_addr = (in_addr_t)addr;
    }
    return flags & MSG_TRUNC ? (int)length : r;
}

static int sk_recv(struct sk *k, void *buf, size_t n, int dontwait)
{
    unsigned st;
    int r;
    if (k->dgram)
        return dg_recv(k, buf, n, dontwait ? MSG_DONTWAIT : 0, 0);
    if (!k->id)
        return fail(ENOTCONN);
    if (k->held_n) {                            /* (bytes a peek took: first, as the stream's next) */
        r = k->held_n < (int)n ? k->held_n : (int)n;
        memcpy(buf, k->held, (size_t)r);
        memmove(k->held, k->held + r, (size_t)(k->held_n - r));
        k->held_n -= r;
        return r;
    }
    if (k->rd_shut)
        return 0;
    r = glos_net_receive(k->id, buf, (unsigned)n, k->nonblock || dontwait ? 0 : k->rcv_ms, &st);
    if (r < 0)
        return fail(err_of(-r));
    if (r == 0 && n && st != GLOS_NETS_CLOSED)
        return fail(st == GLOS_NETS_CONNECTING ? ENOTCONN : EAGAIN);   /* (nothing in the time given) */
    return r;
}

/* (2026-12-18, DOS-Ports: NFS II's TCP play) recv's MSG_PEEK on a stream socket: up to n of the bytes that have come
   (at most PEEK_MAX), not taken: held for the next recv, which has them first. Topped up from the stream without
   waiting; with none held, a blocking socket waits for some (rcv_ms), a non-blocking one says EAGAIN; the peer's
   close with none held is 0. FIONREAD and select count the held bytes. */
static int sk_peek(struct sk *k, void *buf, size_t n, int dontwait)
{
    unsigned st = 0;
    int r;
    if (!k->id)
        return fail(ENOTCONN);
    if (n > PEEK_MAX)
        n = PEEK_MAX;
    if (!n)
        return 0;
    if (!k->held && !(k->held = malloc(PEEK_MAX)))
        return fail(ENOMEM);
    if ((size_t)k->held_n < n && !k->rd_shut) {
        int wait = !k->held_n && !(k->nonblock || dontwait);
        r = glos_net_receive(k->id, k->held + k->held_n, (unsigned)(n - (size_t)k->held_n), wait ? k->rcv_ms : 0, &st);
        if (r > 0)
            k->held_n += r;
        else if (!k->held_n && r < 0)
            return fail(err_of(-r));
        else if (!k->held_n)
            return st == GLOS_NETS_CLOSED ? 0 : fail(st == GLOS_NETS_CONNECTING ? ENOTCONN : EAGAIN);
    }
    r = k->held_n < (int)n ? k->held_n : (int)n;
    memcpy(buf, k->held, (size_t)r);
    return r;
}

static int sk_send(struct sk *k, const void *buf, size_t n, int dontwait)
{
    int r;
    if (k->dgram)
        return dg_send(k, buf, n, dontwait, 0);
    if (!k->id)
        return fail(ENOTCONN);
    r = glos_net_send(k->id, buf, (unsigned)n, k->nonblock || dontwait ? 0 : k->snd_ms);
    if (r < 0)
        return fail(err_of(-r) == EINVAL ? ENOTCONN : err_of(-r));
    if (r == 0 && n)
        return fail(EAGAIN);
    return r;
}

static int ready(struct sk *k)
{
    int avail = 0, st = 0, room = 0;
    int r = 0;
    if (!k->id)
        return k->dgram ? __FSEXT_ready_write : __FSEXT_ready_write | __FSEXT_ready_error;
    if (k->stashed)                             /* (a datagram FIONREAD took: there to be read) */
        return __FSEXT_ready_read | __FSEXT_ready_write;
    if (k->listening) {                         /* (readable: a connection waits for accept()) */
        if (glos_get(k->id, GLOS_PROP_NET_WAITING, &avail) != 0)
            return __FSEXT_ready_error;
        return avail ? __FSEXT_ready_read : 0;
    }
    if (glos_get(k->id, GLOS_PROP_NET_WAITING, &avail) != 0 || glos_get(k->id, GLOS_PROP_NET_STATE, &st) != 0
        || glos_get(k->id, GLOS_PROP_NET_ROOM, &room) != 0)
        return __FSEXT_ready_read | __FSEXT_ready_write | __FSEXT_ready_error;
    if (avail || k->held_n || st == GLOS_NETS_CLOSED || st == GLOS_NETS_FAILED || k->rd_shut)
        r |= __FSEXT_ready_read;                /* (held: a peek's bytes, 2026-12-18) */
    if (st != GLOS_NETS_CONNECTING && (room || st == GLOS_NETS_FAILED))
        r |= __FSEXT_ready_write;
    if (st == GLOS_NETS_FAILED)
        r |= __FSEXT_ready_error;
    return r;
}

static int handler(__FSEXT_Fnumber fn, int *rv, va_list ap)
{
    int fd = va_arg(ap, int);
    struct sk *k = __FSEXT_get_data(fd);
    if (!k)
        return 0;
    switch (fn) {
    case __FSEXT_read: {
        void *buf = va_arg(ap, void *);
        size_t n = va_arg(ap, size_t);
        *rv = sk_recv(k, buf, n, 0);
        return 1;
    }
    case __FSEXT_write: {
        const void *buf = va_arg(ap, const void *);
        size_t n = va_arg(ap, size_t);
        *rv = sk_send(k, buf, n, 0);
        return 1;
    }
    case __FSEXT_ready:
        *rv = ready(k);
        return 1;
    case __FSEXT_close:
        if (k->id)
            glos_net_close(k->id, 0);
        free(k->stash);
        free(k->held);
        free(k);
        __FSEXT_set_data(fd, 0);
        __FSEXT_set_function(fd, 0);
        *rv = _close(fd);
        return 1;
    case __FSEXT_ioctl: {                       /* (ioctl(fd, FIONBIO or FIONREAD, &int)) */
        int cmd = va_arg(ap, int);
        int *arg = va_arg(ap, int *);
        *rv = sk_ioctl(k, cmd, arg);
        return 1;
    }
    case __FSEXT_lseek:
    case __FSEXT_llseek:
        *rv = fail(ESPIPE);
        return 1;
    case __FSEXT_dup:
    case __FSEXT_dup2:
        *rv = fail(EOPNOTSUPP);
        return 1;
    default:
        return 0;
    }
}

static struct sk *sk_of(int fd)
{
    return __FSEXT_get_function(fd) == handler ? __FSEXT_get_data(fd) : 0;
}

int glos_fcntl(int fd, int cmd, ...)
{
    struct sk *k = sk_of(fd);
    va_list ap;
    long arg;
    va_start(ap, cmd);
    arg = va_arg(ap, long);                     /* (an int or a pointer: one word either way) */
    va_end(ap);
    if (k && cmd == F_GETFL)
        return O_RDWR | (k->nonblock ? O_NONBLOCK : 0);
    if (k && cmd == F_SETFL) {
        k->nonblock = (arg & O_NONBLOCK) != 0;
        return 0;
    }
    return fcntl(fd, cmd, arg);
}

#undef ioctl                                    /* (glos/net.h's: DJGPP's own below) */
int glos_ioctl(int fd, int cmd, ...)
{
    struct sk *k = sk_of(fd);
    va_list ap;
    void *arg;
    va_start(ap, cmd);
    arg = va_arg(ap, void *);                   /* (a pointer or an int: one word either way; none, if none given) */
    va_end(ap);
    if (k)
        return sk_ioctl(k, cmd, arg);
    return ioctl(fd, cmd, arg);
}

glos_handle glos_socket_handle(int fd)
{
    struct sk *k = sk_of(fd);
    return k ? k->id : 0;
}


extern void (*__glos_lock_hook)(int take);     /* (glos.c: gloswrap.c's lock once there are threads) */
int socket(int domain, int type, int protocol)
{
    struct glos_version v;
    struct sk *k;
    int fd;
    if (domain != AF_INET)
        return fail(EAFNOSUPPORT);
    if (!(type == SOCK_STREAM && (!protocol || protocol == IPPROTO_TCP))
        && !(type == SOCK_DGRAM && (!protocol || protocol == IPPROTO_UDP)))
        return fail(EPROTONOSUPPORT);
    memset(&v, 0, sizeof v);
    v.size = sizeof v;
    if (glos_version(&v) != 0)
        return fail(ENOSYS);
    {                                           /* may this program use the network's calls? An app may, whoever
                                                   made it one (DOS-GL and SDL make GLOS's INIT call themselves);
                                                   from API 2.3 a full-screen program may too. Asked of GLOS */
        unsigned n = 0;
        int r = glos_net_state(0, 0, &n);
        if (r != 0 && r != GLOS_E_ROOM)
            return fail(ENOSYS);
    }
    if (!(v.machine & GLOS_MACHINE_NET))
        return fail(ENETDOWN);
    if (!(k = calloc(1, sizeof *k)))
        return fail(ENOMEM);
    k->rcv_ms = k->snd_ms = 0xFFFFFFFFu;
    k->dgram = type == SOCK_DGRAM;
    /* (Under the C library's lock, where the program has threads: __FSEXT_alloc_fd opens NUL through the
       transfer buffer, and the descriptors' table is the library's, read by another thread's read or write.) */
    if (__glos_lock_hook)
        __glos_lock_hook(1);
    fd = __FSEXT_alloc_fd(handler);
    if (fd >= 0)
        __FSEXT_set_data(fd, k);
    if (__glos_lock_hook)
        __glos_lock_hook(0);
    if (fd < 0) {
        free(k);
        return -1;
    }
    return fd;
}

int connect(int fd, const struct sockaddr *addr, socklen_t len)
{
    struct sk *k = sk_of(fd);
    const struct sockaddr_in *in = (const struct sockaddr_in *)addr;
    unsigned ip, wait;
    glos_handle id;
    if (!k)
        return fail(ENOTSOCK);
    if (k->dgram) {                             /* where send() goes and whose datagrams recv() takes */
        if (!addr || len < sizeof *in)
            return fail(EINVAL);
        if (in->sin_family != AF_INET)
            return fail(EAFNOSUPPORT);
        if (dg_open(k, 0) != 0)
            return -1;
        k->peer = *in;
        k->connected = 1;
        return 0;
    }
    if (k->id)
        return fail(EISCONN);
    if (!addr || len < sizeof *in)
        return fail(EINVAL);
    if (in->sin_family != AF_INET)
        return fail(EAFNOSUPPORT);
    ip = (unsigned)in->sin_addr.s_addr;         /* (network order: as GLOS keeps an address) */
    wait = k->nonblock ? 0 : k->snd_ms != 0xFFFFFFFFu ? k->snd_ms : CONNECT_MS;
    id = glos_net_connect(ip, ntohs(in->sin_port), wait, k->nagle ? GLOS_NETF_NAGLE : 0);
    if (!id)
        return fail(err_of(glos_error()));
    k->id = id;
    k->peer = *in;
    if (k->nonblock) {
        int st = 0;
        glos_get(id, GLOS_PROP_NET_STATE, &st);
        if (st == GLOS_NETS_CONNECTING)
            return fail(EINPROGRESS);
    }
    return 0;
}

ssize_t send(int fd, const void *buf, size_t n, int flags)
{
    struct sk *k = sk_of(fd);
    return k ? sk_send(k, buf, n, (flags & MSG_DONTWAIT) != 0) : fail(ENOTSOCK);
}

ssize_t recv(int fd, void *buf, size_t n, int flags)
{
    struct sk *k = sk_of(fd);
    if (!k)
        return fail(ENOTSOCK);
    if (flags & ~(MSG_DONTWAIT | MSG_NOSIGNAL | MSG_PEEK | (k->dgram ? MSG_TRUNC : 0)))
        return fail(EOPNOTSUPP);                /* (MSG_WAITALL: not here) */
    if (k->dgram)
        return dg_recv(k, buf, n, flags, 0);
    if (flags & MSG_PEEK)
        return sk_peek(k, buf, n, (flags & MSG_DONTWAIT) != 0);
    return sk_recv(k, buf, n, (flags & MSG_DONTWAIT) != 0);
}

int bind(int fd, const struct sockaddr *addr, socklen_t len)
{
    struct sk *k = sk_of(fd);
    const struct sockaddr_in *in = (const struct sockaddr_in *)addr;
    if (!k)
        return fail(ENOTSOCK);
    if (!addr || len < sizeof *in || k->id || k->bound)
        return fail(EINVAL);                    /* (bound already) */
    if (in->sin_family != AF_INET)
        return fail(EAFNOSUPPORT);
    if (!k->dgram) {                            /* (a stream socket's port, kept for listen(): any address of this
                                                   PC's; 0 there, GLOS's choice) */
        k->bound = ntohs(in->sin_port) ? ntohs(in->sin_port) : 0xFFFF0000u;
        return 0;
    }
    return dg_open(k, ntohs(in->sin_port));     /* (any address of this PC's: the port is what is bound) */
}

/* (2026-12-18) The PC's own IPv4 address (its first interface's, network order as GLOS keeps it), 0 if none. */
static unsigned own_addr(void)
{
    struct glos_net_if f[2];
    unsigned n = 0;
    memset(f, 0, sizeof f);
    f[0].size = f[1].size = sizeof f[0];
    return glos_net_state(f, sizeof f, &n) == 0 || n ? f[0].address : 0;
}

int getsockname(int fd, struct sockaddr *addr, socklen_t *len)
{
    struct sk *k = sk_of(fd);
    struct sockaddr_in in;
    int port = 0, connection;
    if (!k)
        return fail(ENOTSOCK);
    if (!addr || !len)
        return fail(EINVAL);
    connection = k->id && !k->dgram && !k->listening;
    if (k->id && glos_get(k->id, GLOS_PROP_NET_NEAR_PORT, &port) != 0)       /* (2.39: this end's own, a
                                                   connection's too) */
        glos_get(k->id, GLOS_PROP_NET_PORT, &port);     /* (before 2.39: a datagram's and a listening port's own,
                                                   a connection's far end's) */
    else if (!k->id && !k->dgram && k->bound && k->bound != 0xFFFF0000u)
        port = (int)k->bound;
    memset(&in, 0, sizeof in);
    if (connection)
        in.sin_addr.s_addr = (in_addr_t)own_addr();     /* (a connection's near address: the PC's, as Linux says) */
    in.sin_family = AF_INET;
    in.sin_port = htons((unsigned short)port);
    memcpy(addr, &in, *len < sizeof in ? *len : sizeof in);
    *len = sizeof in;
    return 0;
}

ssize_t sendto(int fd, const void *buf, size_t n, int flags, const struct sockaddr *addr, socklen_t len)
{
    struct sk *k = sk_of(fd);
    if (!k)
        return fail(ENOTSOCK);
    if (!k->dgram)
        return sk_send(k, buf, n, (flags & MSG_DONTWAIT) != 0);    /* (a stream's other end is the one it has) */
    if (addr && len < sizeof(struct sockaddr_in))
        return fail(EINVAL);
    return dg_send(k, buf, n, (flags & MSG_DONTWAIT) != 0, (const struct sockaddr_in *)addr);
}

ssize_t recvfrom(int fd, void *buf, size_t n, int flags, struct sockaddr *addr, socklen_t *len)
{
    struct sk *k = sk_of(fd);
    struct sockaddr_in in;
    int r;
    if (!k)
        return fail(ENOTSOCK);
    if (flags & ~(MSG_DONTWAIT | MSG_NOSIGNAL | MSG_PEEK | (k->dgram ? MSG_TRUNC : 0)))
        return fail(EOPNOTSUPP);
    if (!k->dgram) {
        r = flags & MSG_PEEK ? sk_peek(k, buf, n, (flags & MSG_DONTWAIT) != 0)
                             : sk_recv(k, buf, n, (flags & MSG_DONTWAIT) != 0);
        if (r >= 0 && addr && len) {
            memcpy(addr, &k->peer, *len < sizeof k->peer ? *len : sizeof k->peer);
            *len = sizeof k->peer;
        }
        return r;
    }
    if ((r = dg_recv(k, buf, n, flags, &in)) >= 0 && addr && len) {
        memcpy(addr, &in, *len < sizeof in ? *len : sizeof in);
        *len = sizeof in;
    }
    return r;
}

int listen(int fd, int backlog)
{
    struct sk *k = sk_of(fd);
    glos_handle id;
    if (!k)
        return fail(ENOTSOCK);
    if (k->dgram)
        return fail(EOPNOTSUPP);
    if (k->listening)
        return 0;                               /* (listening already: the backlog stays) */
    if (k->id)
        return fail(EISCONN);
    backlog = backlog < 1 ? 1 : backlog > 8 ? 8 : backlog;     /* (GLOS takes 1 to 8) */
    id = glos_net_listen(k->bound == 0xFFFF0000u ? 0 : k->bound, (unsigned)backlog, 0);
    if (!id)
        return fail(glos_error() == GLOS_E_REFUSED ? EADDRINUSE : err_of(glos_error()));
    k->id = id;
    k->listening = 1;
    return 0;
}

int accept(int fd, struct sockaddr *addr, socklen_t *len)
{
    struct sk *k = sk_of(fd), *n;
    unsigned ip = 0, port = 0;
    glos_handle id;
    int nfd;
    if (!k)
        return fail(ENOTSOCK);
    if (!k->listening)
        return fail(EINVAL);
    id = glos_net_accept(k->id, k->nonblock ? 0 : k->rcv_ms, k->nagle ? GLOS_NETF_NAGLE : 0, &ip, &port);
    if (!id)
        return fail(glos_error() == GLOS_E_NET_TIMEOUT ? (k->nonblock ? EAGAIN : ETIMEDOUT) : err_of(glos_error()));
    if (!(n = calloc(1, sizeof *n))) {
        glos_net_close(id, 0);
        return fail(ENOMEM);
    }
    n->id = id;
    n->rcv_ms = n->snd_ms = 0xFFFFFFFFu;
    n->peer.sin_family = AF_INET;
    n->peer.sin_addr.s_addr = ip;               /* (network order, as GLOS keeps an address) */
    n->peer.sin_port = htons((unsigned short)port);
    if (__glos_lock_hook)
        __glos_lock_hook(1);
    nfd = __FSEXT_alloc_fd(handler);
    if (nfd >= 0)
        __FSEXT_set_data(nfd, n);
    if (__glos_lock_hook)
        __glos_lock_hook(0);
    if (nfd < 0) {
        glos_net_close(id, 0);
        free(n);
        return -1;
    }
    if (addr && len) {
        memcpy(addr, &n->peer, *len < sizeof n->peer ? *len : sizeof n->peer);
        *len = sizeof n->peer;
    }
    return nfd;
}

static int sk_ioctl(struct sk *k, int cmd, int *arg)
{
    int w = 0;
    if (!arg)
        return fail(EINVAL);
    if ((unsigned)cmd == FIONBIO) {
        k->nonblock = *arg != 0;
        return 0;
    }
    if ((unsigned)cmd != FIONREAD)
        return fail(EINVAL);
    if (k->dgram) {
        *arg = dg_peek(k);                      /* (the next datagram's size: 2026-12-18) */
        return 0;
    }
    if (k->id && !k->listening && glos_get(k->id, GLOS_PROP_NET_WAITING, &w) != 0)
        w = 0;
    *arg = k->listening ? 0 : w + k->held_n;    /* (held: a peek's, 2026-12-18) */
    return 0;
}

int ioctlsocket(int fd, long cmd, unsigned long *argp)
{
    struct sk *k = sk_of(fd);
    int v, r;
    if (!k)
        return fail(ENOTSOCK);
    if (!argp)
        return fail(EINVAL);
    v = (int)*argp;
    r = sk_ioctl(k, (int)cmd, &v);
    if (r == 0)
        *argp = (unsigned long)v;
    return r;
}

int gethostname(char *name, int len)
{
    struct glos_net_if f[2];
    unsigned n = 0;
    int i;
    if (!name || len < 1)
        return fail(EINVAL);
    memset(f, 0, sizeof f);
    f[0].size = f[1].size = sizeof f[0];
    if (glos_net_state(f, sizeof f, &n) != 0 && !n)        /* (room in bytes, as GLOS counts it) */
        return fail(ENOSYS);
    for (i = 0; i + 1 < len && i < (int)sizeof f[0].host && f[0].host[i]; i++)
        name[i] = f[0].host[i];
    name[i] = 0;
    if (!name[0])
        snprintf(name, (size_t)len, "glos");            /* (no name set: GLOS's own default) */
    return 0;
}

int shutdown(int fd, int how)
{
    struct sk *k = sk_of(fd);
    if (!k)
        return fail(ENOTSOCK);
    if (!k->id)
        return fail(ENOTCONN);
    if (how != SHUT_RD)
        return fail(EOPNOTSUPP);                /* (a half-close isn't in GLOS's NET: close() instead) */
    k->rd_shut = 1;
    return 0;
}

static unsigned ms_of(const void *val, socklen_t len)
{
    const struct timeval *tv = val;
    unsigned long ms;
    if (len < sizeof *tv)
        return 0xFFFFFFFFu;
    ms = (unsigned long)tv->tv_sec * 1000 + (unsigned long)tv->tv_usec / 1000;
    return ms ? (unsigned)ms : 0xFFFFFFFFu;     /* (0: for ever, as BSD has it) */
}

int setsockopt(int fd, int level, int name, const void *val, socklen_t len)
{
    struct sk *k = sk_of(fd);
    if (!k)
        return fail(ENOTSOCK);
    if (level == SOL_SOCKET && name == SO_RCVTIMEO)
        k->rcv_ms = ms_of(val, len);
    else if (level == SOL_SOCKET && name == SO_SNDTIMEO)
        k->snd_ms = ms_of(val, len);
    else if (level == SOL_SOCKET && name == SO_REUSEADDR && len >= sizeof(int))
        k->reuse = *(const int *)val != 0;      /* (a datagram socket's, before bind(); a stream's: nothing) */
    else if (level == SOL_SOCKET && name == SO_BROADCAST && len >= sizeof(int) && k->dgram) {
        k->bcast = *(const int *)val != 0;
        if (k->id)
            glos_set(k->id, GLOS_PROP_NET_BROADCAST, k->bcast);
    } else if (level == SOL_SOCKET && (name == SO_KEEPALIVE || name == SO_RCVBUF || name == SO_SNDBUF))
        ;                                       /* (hints: GLOS's buffers are what they are) */
    else if (level == IPPROTO_TCP && name == TCP_NODELAY && len >= sizeof(int))
        k->nagle = !*(const int *)val;          /* (before connect(): GLOS sets it with the connection) */
    else
        return fail(EINVAL);
    return 0;
}

int getsockopt(int fd, int level, int name, void *val, socklen_t *len)
{
    struct sk *k = sk_of(fd);
    int v;
    if (!k)
        return fail(ENOTSOCK);
    if (!val || !len || *len < sizeof(int))
        return fail(EINVAL);
    if (level == SOL_SOCKET && name == SO_TYPE) {
        v = k->dgram ? SOCK_DGRAM : SOCK_STREAM;
    } else if (level == SOL_SOCKET && name == SO_BROADCAST) {
        v = k->bcast;
    } else if (level == SOL_SOCKET && name == SO_REUSEADDR) {
        v = k->reuse;
    } else if (level == SOL_SOCKET && (name == SO_RCVBUF || name == SO_SNDBUF)) {
        v = 16384;
    } else if (level == SOL_SOCKET && name == SO_ERROR) {
        int st = 0;
        v = k->err;
        if (!v && !k->dgram && k->id && glos_get(k->id, GLOS_PROP_NET_STATE, &st) == 0 && st == GLOS_NETS_FAILED) {
            char c;
            int r = glos_net_receive(k->id, &c, 0, 0, 0);       /* (the reason, from an empty read) */
            if (r < 0)
                v = err_of(-r);
        }
        k->err = 0;
    } else {
        return fail(EINVAL);
    }
    *(int *)val = v;
    *len = sizeof(int);
    return 0;
}

int getpeername(int fd, struct sockaddr *addr, socklen_t *len)
{
    struct sk *k = sk_of(fd);
    if (!k)
        return fail(ENOTSOCK);
    if (k->dgram ? !k->connected : !k->id)
        return fail(ENOTCONN);
    if (!addr || !len)
        return fail(EINVAL);
    memcpy(addr, &k->peer, *len < sizeof k->peer ? *len : sizeof k->peer);
    *len = sizeof k->peer;
    return 0;
}

/* ---- addresses */

int inet_aton(const char *s, struct in_addr *a)
{
    unsigned long part[4];
    int n = 0;
    for (;;) {
        char *e;
        if (*s < '0' || *s > '9')
            return 0;
        part[n] = strtoul(s, &e, 10);
        if (part[n] > 255 || e == s)
            return 0;
        s = e;
        n++;
        if (!*s)
            break;
        if (*s != '.' || n == 4)
            return 0;
        s++;
    }
    if (n != 4)
        return 0;
    if (a)
        a->s_addr = htonl(part[0] << 24 | part[1] << 16 | part[2] << 8 | part[3]);
    return 1;
}

in_addr_t inet_addr(const char *s)
{
    struct in_addr a;
    return inet_aton(s, &a) ? a.s_addr : INADDR_NONE;
}

char *inet_ntoa(struct in_addr a)
{
    static char buf[INET_ADDRSTRLEN];
    unsigned long v = ntohl(a.s_addr);
    sprintf(buf, "%lu.%lu.%lu.%lu", v >> 24, (v >> 16) & 255, (v >> 8) & 255, v & 255);
    return buf;
}

int inet_pton(int af, const char *s, void *dst)
{
    if (af != AF_INET)
        return fail(EAFNOSUPPORT);
    return inet_aton(s, dst);
}

const char *inet_ntop(int af, const void *src, char *dst, socklen_t size)
{
    const char *t;
    if (af != AF_INET) {
        errno = EAFNOSUPPORT;
        return 0;
    }
    t = inet_ntoa(*(const struct in_addr *)src);
    if (strlen(t) >= size) {
        errno = ENOBUFS;
        return 0;
    }
    return strcpy(dst, t);
}

/* ---- names */

#define LOOKUP_MS 10000u

static int lookup(const char *name, in_addr_t *a)
{
    struct in_addr ia;
    unsigned ip;
    if (inet_aton(name, &ia)) {
        *a = ia.s_addr;
        return 0;
    }
    int g = glos_net_resolve(name, LOOKUP_MS, &ip);
    if (g != 0)
        return g;
    *a = (in_addr_t)ip;
    return 0;
}

static int port_of(const char *service, unsigned *port)
{
    static const struct { const char *name; unsigned port; } known[] = {
        { "ftp", 21 }, { "ssh", 22 }, { "telnet", 23 }, { "smtp", 25 }, { "domain", 53 }, { "http", 80 },
        { "pop3", 110 }, { "ntp", 123 }, { "imap", 143 }, { "https", 443 }, { "imaps", 993 }, { 0, 0 } };
    char *e;
    int i;
    unsigned long v;
    if (!service) {
        *port = 0;
        return 0;
    }
    v = strtoul(service, &e, 10);
    if (*service && !*e && v <= 65535) {
        *port = (unsigned)v;
        return 0;
    }
    for (i = 0; known[i].name; i++)
        if (!strcmp(known[i].name, service)) {
            *port = known[i].port;
            return 0;
        }
    return -1;
}

int getaddrinfo(const char *node, const char *service, const struct addrinfo *hints, struct addrinfo **res)
{
    struct addrinfo *ai;
    struct sockaddr_in *in;
    in_addr_t a = htonl(INADDR_LOOPBACK);
    unsigned port;
    int flags = hints ? hints->ai_flags : 0, g;
    if (!node && !service)
        return EAI_NONAME;
    if (hints && hints->ai_family != AF_UNSPEC && hints->ai_family != AF_INET)
        return EAI_FAMILY;
    if (hints && hints->ai_socktype && hints->ai_socktype != SOCK_STREAM && hints->ai_socktype != SOCK_DGRAM)
        return EAI_SOCKTYPE;
    if (port_of(service, &port) != 0 || ((flags & AI_NUMERICSERV) && service && !*service))
        return EAI_SERVICE;
    if (!node) {
        a = flags & AI_PASSIVE ? htonl(INADDR_ANY) : htonl(INADDR_LOOPBACK);
    } else if (flags & AI_NUMERICHOST) {
        struct in_addr ia;
        if (!inet_aton(node, &ia))
            return EAI_NONAME;
        a = ia.s_addr;
    } else if ((g = lookup(node, &a)) != 0) {
        return g == GLOS_E_NET_NAME ? EAI_NONAME : g == GLOS_E_NET_TIMEOUT ? EAI_AGAIN : EAI_FAIL;
    }
    if (!(ai = calloc(1, sizeof *ai + sizeof *in)))
        return EAI_MEMORY;
    in = (struct sockaddr_in *)(ai + 1);
    in->sin_family = AF_INET;
    in->sin_port = htons((unsigned short)port);
    in->sin_addr.s_addr = a;
    ai->ai_family = AF_INET;
    ai->ai_socktype = hints && hints->ai_socktype == SOCK_DGRAM ? SOCK_DGRAM : SOCK_STREAM;
    ai->ai_protocol = ai->ai_socktype == SOCK_DGRAM ? IPPROTO_UDP : IPPROTO_TCP;
    ai->ai_addrlen = sizeof *in;
    ai->ai_addr = (struct sockaddr *)in;
    if ((flags & AI_CANONNAME) && node)
        ai->ai_canonname = strdup(node);
    *res = ai;
    return 0;
}

void freeaddrinfo(struct addrinfo *res)
{
    while (res) {
        struct addrinfo *next = res->ai_next;
        free(res->ai_canonname);
        free(res);
        res = next;
    }
}

const char *gai_strerror(int e)
{
    switch (e) {
    case 0:
        return "Success";
    case EAI_AGAIN:
        return "No answer from the name server";
    case EAI_FAIL:
        return "The network is down";
    case EAI_FAMILY:
        return "Address family not supported";
    case EAI_MEMORY:
        return "Out of memory";
    case EAI_NONAME:
        return "No such name";
    case EAI_SERVICE:
        return "Unknown service";
    case EAI_SOCKTYPE:
        return "Socket type not supported";
    default:
        return "Unknown error";
    }
}

struct hostent *gethostbyname(const char *name)
{
    static struct hostent h;
    static char hname[128];
    static in_addr_t addr;
    static char *list[2];
    int g;
    if ((g = lookup(name, &addr)) != 0) {
        h_errno = g == GLOS_E_NET_NAME ? HOST_NOT_FOUND : g == GLOS_E_NET_TIMEOUT ? TRY_AGAIN : NO_RECOVERY;
        return 0;
    }
    strncpy(hname, name, sizeof hname - 1);
    list[0] = (char *)&addr;
    list[1] = 0;
    h.h_name = hname;
    h.h_aliases = list + 1;
    h.h_addrtype = AF_INET;
    h.h_length = 4;
    h.h_addr_list = list;
    return &h;
}

const char *glos_net_strerror(int e)
{
    switch (e) {
    case ENETDOWN:
        return "Network is down";
    case ETIMEDOUT:
        return "Connection timed out";
    case ECONNREFUSED:
        return "Connection refused";
    case ECONNRESET:
        return "Connection reset by peer";
    case ENOTCONN:
        return "Socket is not connected";
    case EINPROGRESS:
        return "Operation now in progress";
    case EISCONN:
        return "Socket is already connected";
    case ENOTSOCK:
        return "Not a socket";
    case EAFNOSUPPORT:
        return "Address family not supported";
    case EPROTONOSUPPORT:
        return "Protocol not supported";
    case EOPNOTSUPP:
        return "Operation not supported";
    case ENOBUFS:
        return "No buffer space available";
    default:
        return strerror(e);
    }
}
