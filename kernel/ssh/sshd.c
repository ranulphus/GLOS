/* The SSH server in the kernel (PRD §7; M3 item 6). lwIP's TCP (port 22)
 * lives in the net thread, the protocol (ssh.c) in the ssh thread, of the
 * bulk class: a key exchange takes hundreds of milliseconds on a 486 and
 * must not hold the network up. Between them, per connection, two rings,
 * each with one writer and one reader, so neither side waits on a lock:
 *   rx  bytes from the client: the net thread writes, the ssh thread reads;
 *   tx  bytes to the client: the other way round.
 * The host key and AUTHKEYS come from KEYS\ in GLOS's folder (bootinfo);
 * without a host key there is no SSH (GLOS-SSH off). A command is a
 * built-in "glos ..." one, or a command line for GLOS's shell and the agent
 * (kernel/dos/agent.c), whose output and exit code come back here. */
#include <string.h>

#include "lwip/tcp.h"

#include "glos/bootinfo.h"
#include "glos/tz.h"
#include "bdisk.h"
#include "scon.h"
#include "starts.h"
#include "cpurate.h"
#include "shsess.h"
#include "../fs/defragrun.h"
#include "agent.h"
#include "cache.h"
#include "clip.h"
#include "clock.h"
#include "glos/config.h"
#include "glos/api.h"
#include "kcfg.h"
#include "app.h"
#include "ipconf.h"
#include "pingfmt.h"
#include "tabfmt.h"
#include "dnsfmt.h"
#include "randombytes.h"
#include "glos/config.h"
#include "arch.h"
#include "devlist.h"
#include "desk.h"
#include "display.h"
#include "own.h"
#include "mode/edid.h"
#include "mode/timing.h"
#include "io.h"
#include "idle.h"
#include "hwmon.h"
#include "power.h"
#include "joy.h"
#include "pnpbus.h"
#include "usb.h"
#include "usbline.h"
#include "kmod.h"
#include "kprintf.h"
#include "mixer.h"
#include "mm.h"
#include "pmc.h"
#include "slip.h"
#include "pci.h"
#include "keymap.h"
#include "diskcmd.h"
#include "ndcmd.h"
#include "dos.h"
#include "dpmi.h"
#include "endsess.h"
#include "gdbprog.h"
#include "nic.h"
#include "sched.h"
#include "session.h"
#include "glos/region.h"
#include "glos/cp.h"
#include "sftp.h"
#include "secrets.h"
#include "services.h"
#include "shot.h"
#include "ssh.h"
#include "sshbuf.h"
#include "sshd.h"
#include "sshauth.h"
#include "sock.h"
#include "timer.h"
#include "uart.h"
#include "vm.h"
#include "vnc.h"
#include "ndm.h"

#define NCONN      4
#define RING       0x10000u                     /* a power of two */
#define GRACE      (60 * 1024)                  /* ticks to log in */

struct ring {
    u8 *buf;
    volatile u32 head, tail;                    /* head: next write; tail: next read */
};

struct sconn {
    u8 used;
    volatile u8 net_closed;                     /* net -> ssh: the peer or the stack ended it */
    volatile u8 ssh_done;                       /* ssh -> net: close once tx is empty */
    volatile u8 ending;                         /* ssh -> anyone: its client has still to answer the close of a
                                                   channel whose program ended (sshd_ending) */
    struct tcp_pcb *pcb;                        /* the net thread's */
    struct ssh_conn *conn;                      /* the ssh thread's */
    struct ring rx, tx;
    u32 since;
    u32 done_at;                                /* the net thread's: when it first saw ssh_done (0: not yet) */
    u32 ip;                                     /* the client's address (sshauth.c: wrong passwords counted by it) */
    volatile u8 reset;                          /* ssh -> net: dropped by `glos ssh reset`: reset at once, no linger */
    u8 stalled;                                 /* the ssh thread's: its client took nothing for SEND_STALL */
    u32 nochan_since;                           /* the ssh thread's: logged in and no channel open since (|1; 0 while
                                                   one is): an idle ssh master's (ControlPersist) */
};

#define LINGER     (3 * 1024)                   /* ticks a done session's output may take to drain: then dropped */

static struct sconn conns[NCONN];
static u8 ssh_is_on;                            /* (a host key: connections are taken) */
static u8 hostkey_wanted, hostkey_seeded;
static volatile u8 net_listening;               /* (a network, and port 22 listened on) */
void kcfg_writer_kick(void);
static struct ssh_server srv;
static struct waitq sshq = WAITQ("network");
static struct thread *ssh_thread;
static volatile u8 ssh_kick;
static void (*kick_net)(void);
static struct sftp *sftps[8];                   /* SFTP sessions, kept until they have closed their files */

/* The channel's SFTP session, or NULL. A channel's user pointer is an SFTP session's only on the "sftp"
   subsystem's channels: a local ask channel's is its slot's number (asks_turn), and taken for a session it was
   written through, a byte of the system VM's interrupt vectors (2026-11-30: the 486's GLOS gone at an ssh
   client's end during PING -t, the timer's vector made 0070:0001 by "gone = 1"; since S2b). And a session
   sftp_turn has freed is nobody's. */
static struct sftp *sftp_of(const struct ssh_chan *ch)
{
    void *u = ssh_chan_user(ch);
    u32 i;
    if (u)
        for (i = 0; i < ARRAY_SIZE(sftps); i++)
            if (sftps[i] == u)
                return sftps[i];
    return NULL;
}

/* ---- rings: one writer, one reader; x86 keeps stores in order */

static u32 ring_used(const struct ring *r) { return r->head - r->tail; }

static u32 ring_put(struct ring *r, const u8 *p, u32 n)
{
    u32 room = RING - ring_used(r), i;
    if (n > room)
        n = room;
    for (i = 0; i < n; i++)
        r->buf[(r->head + i) & (RING - 1)] = p[i];
    __asm__ volatile("" ::: "memory");
    r->head += n;
    return n;
}

static u32 ring_get(struct ring *r, u8 *p, u32 max)
{
    u32 n = ring_used(r), i;
    if (n > max)
        n = max;
    for (i = 0; i < n; i++)
        p[i] = r->buf[(r->tail + i) & (RING - 1)];
    __asm__ volatile("" ::: "memory");
    r->tail += n;
    return n;
}

/* From the net thread's lwIP callbacks, which run with interrupts on. */
static void wake_ssh(void)
{
    u32 f;
    __asm__ volatile("pushfl; popl %0; cli" : "=r"(f) :: "memory");
    ssh_kick = 1;
    thread_wake(&sshq);
    if (f & 0x200)
        sti();
}

void sshd_wake(void) { wake_ssh(); }

static void wake_ssh_arg(void *arg) { (void)arg; wake_ssh(); }

static void stream_at(u32 tick);

void sshd_turn_at(u32 tick) { stream_at(tick); }

/* ---- the net thread's side */

static err_t on_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    struct sconn *s = arg;
    struct pbuf *q;
    (void)err;
    if (!p) {
        s->net_closed = 1;
        wake_ssh();
        return ERR_OK;
    }
    if (RING - ring_used(&s->rx) < p->tot_len)
        return ERR_MEM;                         /* lwIP offers it again later */
    for (q = p; q; q = q->next)
        ring_put(&s->rx, q->payload, q->len);
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);
    wake_ssh();
    return ERR_OK;
}

static err_t on_sent(void *arg, struct tcp_pcb *pcb, u16_t len)
{
    (void)arg;
    (void)pcb;
    (void)len;
    wake_ssh();                                 /* room for more output */
    return ERR_OK;
}

static void on_err(void *arg, err_t err)
{
    struct sconn *s = arg;
    (void)err;
    s->pcb = NULL;                              /* lwIP has freed it */
    s->net_closed = 1;
    wake_ssh();
}

/* (the net thread's) A slot whose session is over and whose output has all gone to TCP: its pcb closed (TCP still
   sends what it holds), the slot free. */
static void slot_free(struct sconn *s)
{
    s->tx.head = s->tx.tail = 0;
    s->rx.head = s->rx.tail = 0;
    if (s->pcb) {
        tcp_arg(s->pcb, NULL);
        tcp_recv(s->pcb, NULL);
        tcp_sent(s->pcb, NULL);
        tcp_err(s->pcb, NULL);
        if (tcp_close(s->pcb) != ERR_OK)
            tcp_abort(s->pcb);
        s->pcb = NULL;
    }
    s->used = 0;
}

/* ---- a connection turned away with a line it can show: RFC 4253 4.2 lets a server send lines before its version
   string (`ssh -v` prints them), so "busy" is tellable from outside, not a reset that looks like a dead sshd (the P3
   and bench A, 2026-12-09/10: idle ssh masters, ControlPersist 3600, held all four slots, and every new connection
   was reset with ping answering; taken for a crash). The line sent, the sending half closed, what the client sends
   taken and dropped until it closes (a reset before it read the line would lose it), given up after about 10 s. */
#define IDLE_GIVE_WAY (30 * 1024)               /* ticks with no channel before a connection gives way to a refused one */
static volatile u32 busy_at;                    /* (net -> ssh: a connection refused for busy then, |1; 0: none) */

static err_t refused_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    (void)arg, (void)err;
    if (p) {
        tcp_recved(pcb, p->tot_len);
        pbuf_free(p);
        return ERR_OK;
    }
    tcp_recv(pcb, NULL);
    tcp_poll(pcb, NULL, 0);
    if (tcp_close(pcb) != ERR_OK) {
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    return ERR_OK;
}

static err_t refused_poll(void *arg, struct tcp_pcb *pcb)  /* (every 2 s: 5 of them, then dropped) */
{
    u32 n = (u32)arg + 1;
    if (n < 5) {
        tcp_arg(pcb, (void *)n);
        return ERR_OK;
    }
    tcp_recv(pcb, NULL);
    tcp_poll(pcb, NULL, 0);
    tcp_abort(pcb);
    return ERR_ABRT;
}

static err_t refuse_with(struct tcp_pcb *pcb, const char *line)
{
    tcp_arg(pcb, (void *)0);
    tcp_err(pcb, NULL);
    tcp_recv(pcb, refused_recv);
    tcp_poll(pcb, refused_poll, 4);
    if (tcp_write(pcb, line, (u16)strlen(line), TCP_WRITE_FLAG_COPY) != ERR_OK || tcp_shutdown(pcb, 0, 1) != ERR_OK) {
        tcp_recv(pcb, NULL);
        tcp_poll(pcb, NULL, 0);
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    tcp_output(pcb);
    return ERR_OK;
}

/* (2026-12-18, DOS-Ports' masters on athlon64: refused first, the idlest given way after, a retry needed) One new
   connection that finds every slot taken waits here, PARK_TICKS at most, while give_way_turn closes the slot idle
   longest (as for a refusal: busy_at); the net thread's poll then gives it the slot freed (slot_take), and what its
   client sent meanwhile, held by lwIP (parked_recv's ERR_MEM: its window shut), comes to on_recv. Nothing freed in
   time (no slot idle long enough): refused as before, the line said. A second one while one waits: refused. */
#define PARK_TICKS (5 * 1024)
static struct tcp_pcb *parked;                  /* (the net thread's) */
static u32 parked_at;

static err_t parked_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    (void)arg, (void)err;
    if (p)
        return ERR_MEM;                         /* (kept by lwIP, given again at its next turn: the slot's then) */
    tcp_recv(pcb, NULL);                        /* (its client gave up first) */
    tcp_err(pcb, NULL);
    parked = NULL;
    if (tcp_close(pcb) != ERR_OK) {
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    return ERR_OK;
}

static void parked_err(void *arg, err_t err)    /* (lwIP has freed it: reset by its client) */
{
    (void)arg, (void)err;
    parked = NULL;
}

static err_t refuse_busy(struct tcp_pcb *pcb)
{
    return refuse_with(pcb, "GLOS: busy: all 4 SSH connections are in use. One with nothing open for 30 s gives "
                            "way: try again shortly. (An idle ssh master holds one: ssh -O exit.)\r\n");
}

/* A free slot i given the connection pcb (on_accept's, or a parked one's). */
static void slot_take(int i, struct tcp_pcb *pcb)
{
    conns[i].used = 1;
    conns[i].net_closed = conns[i].ssh_done = 0;
    conns[i].rx.head = conns[i].rx.tail = conns[i].tx.head = conns[i].tx.tail = 0;
    conns[i].pcb = pcb;
    conns[i].since = timer_ticks();
    conns[i].done_at = 0;
    conns[i].reset = conns[i].stalled = 0;
    conns[i].nochan_since = 0;
    conns[i].ip = ip4_addr_get_u32(ip_2_ip4(&pcb->remote_ip));
    tcp_arg(pcb, &conns[i]);
    tcp_recv(pcb, on_recv);
    tcp_sent(pcb, on_sent);
    tcp_err(pcb, on_err);
    tcp_nagle_disable(pcb);
    wake_ssh();
}

/* The net thread's poll: the parked connection a slot as soon as one is free (one whose session is over, freed
   now), or refused once it has waited PARK_TICKS. */
static void parked_turn(void)
{
    int i;
    if (!parked)
        return;
    for (i = 0; i < NCONN && conns[i].used; i++) ;
    if (i == NCONN)
        for (i = 0; i < NCONN && !(conns[i].ssh_done && !ring_used(&conns[i].tx)); i++)
            ;
    if (i < NCONN) {
        struct tcp_pcb *pcb = parked;
        if (conns[i].used)
            slot_free(&conns[i]);
        parked = NULL;
        busy_at = 0;                            /* (in: nothing more to give way for) */
        kprintf("GLOS-SSH parked connection in slot=%d after=%ums\n", i, (timer_ticks() - parked_at) * 1000u / 1024u);
        slot_take(i, pcb);
        tcp_recved(pcb, 0);                     /* (lwIP's held bytes: at its next turn, to on_recv) */
        return;
    }
    if ((s32)(timer_ticks() - parked_at) >= (s32)PARK_TICKS) {
        struct tcp_pcb *pcb = parked;
        parked = NULL;
        kprintf("GLOS-SSH refuse reason=busy parked=%us: no slot gave way\n", PARK_TICKS / 1024);
        if (refuse_busy(pcb) == ERR_ABRT)
            return;
    }
}

static err_t on_accept(void *arg, struct tcp_pcb *pcb, err_t err)
{
    int i;
    (void)arg;
    if (err != ERR_OK || !pcb)
        return ERR_VAL;
    if (!ssh_is_on || sshauth_held(ip4_addr_get_u32(ip_2_ip4(&pcb->remote_ip)))) {
        /* (no host key yet: it is being made, at first start; or an address that kept guessing, its 30 s) */
        kprintf("GLOS-SSH refuse reason=%s\n", ssh_is_on ? "held" : "no-hostkey-yet");
        if (!ssh_is_on)
            return refuse_with(pcb, "GLOS: SSH starts in a moment: its host key is being made. Try again soon.\r\n");
        tcp_abort(pcb);                         /* (an address that kept guessing: nothing said) */
        return ERR_ABRT;
    }
    for (i = 0; i < NCONN && conns[i].used; i++) ;
    if (i == NCONN)                             /* (none free: one whose session is over, its output all with TCP,
                                                   freed now and not at the next poll. A client's next connection
                                                   straight after its last was refused while four were held:
                                                   sshreset, 2026-12-05) */
        for (i = 0; i < NCONN && !(conns[i].ssh_done && !ring_used(&conns[i].tx)); i++)
            ;
    if (i < NCONN && conns[i].used)
        slot_free(&conns[i]);
    if (i == NCONN) {
        busy_at = timer_ticks() | 1;
        wake_ssh();                             /* (give_way_turn: the connection idle longest gives way) */
        if (!parked) {                          /* (parked while it does: parked_turn) */
            parked = pcb, parked_at = timer_ticks();
            tcp_arg(pcb, NULL);
            tcp_recv(pcb, parked_recv);
            tcp_err(pcb, parked_err);
            kprintf("GLOS-SSH parked: every slot taken, the idlest asked to give way\n");
            return ERR_OK;
        }
        kprintf("GLOS-SSH refuse reason=busy\n");
        return refuse_busy(pcb);
    }
    slot_take(i, pcb);
    return ERR_OK;
}

void sshd_net_start(void (*kick)(void))
{
    struct tcp_pcb *pcb;
    kick_net = kick;
    if (!ssh_thread)
        return;
    pcb = tcp_new();
    if (!pcb || tcp_bind(pcb, IP_ADDR_ANY, 22) != ERR_OK || !(pcb = tcp_listen(pcb))) {
        kprintf("GLOS-SSH error=listen\n");
        return;
    }
    tcp_accept(pcb, on_accept);
    kprintf("GLOS-SSH listen port=22 authkeys=%u\n", srv.n_authkeys);
    net_listening = 1;
    if (hostkey_wanted)
        kcfg_writer_kick();                     /* (its host key made now that it can be reached: sshauth.c) */
}

/* Something for a client has still to leave the PC: bytes waiting for TCP, or given to TCP and not yet sent or
   acknowledged. (Any context: looked at, not touched. GLOS's exit waits for it: kernel/dos/agent.c.) */
/* The turns the SSH thread has finished (any context): GLOS's exit waits for it to have taken one after a job's
   end was its to tell, so that the news is queued and sshd_ending() knows of the channel (kernel/dos/agent.c). */
static volatile u32 turns;
u32 sshd_turns(void) { return turns; }

/* Where the SSH thread is in its turn (any context reads it): what it waits in when its turns stop. The net thread
   accepts connections and the SSH thread alone frees them, so a thread stuck in one of these leaves the slots
   taken and every new connection reset (the P3, 2026-11-26 18:33: ping answered, ssh "Connection reset by peer"
   until the owner's reset). sshd_net_poll says so once, naming it. */
static const char *volatile ssh_in = "wait";
#define STUCK_TICKS (15 * 1024)                 /* (15 s with a connection waiting and no turn) */

/* The shell sessions that run a command for a client (ssh HOST COMMAND) and have not ended (any context): each
   ends when its command has, and its client is then told the exit status. GLOS's exit waits for them. */
static volatile u32 commands;
/* ... and those ended whose channel is not gone yet (its exit status, EOF and CLOSE queued, its client's CLOSE still
   to come): counted from before the session is dropped until k_gone, so that GLOS's exit never sees none between
   the session's end and its channel's close going out (2026-12-17: apps-486dx2's last spinner, its client never told:
   the exit looked in that gap on the 486, every time; on the bf6 it had a turn's luck). */
static struct ssh_chan *closing[16];
static volatile u32 nclosing;
u32 sshd_commands(void) { return commands + nclosing; }

static void closing_add(struct ssh_chan *ch)
{
    u32 i;
    for (i = 0; i < ARRAY_SIZE(closing); i++)
        if (!closing[i]) {
            closing[i] = ch;
            nclosing++;
            return;
        }
}

static void closing_gone(struct ssh_chan *ch)
{
    u32 i;
    for (i = 0; i < ARRAY_SIZE(closing); i++)
        if (closing[i] == ch) {
            closing[i] = 0;
            nclosing--;
        }
}

int sshd_unsent(void)
{
    int i;
    for (i = 0; i < NCONN; i++) {
        const struct sconn *s = &conns[i];
        const struct tcp_pcb *pcb = s->pcb;
        if (s->used && (ring_used(&s->tx) || (pcb && (pcb->unsent || pcb->unacked))))
            return 1;
    }
    return 0;
}

/* A client has still to answer the close of a channel whose program ended: until it does, it may not have that
   program's exit status, though TCP has had it acknowledged (in Loop A, 86Box's SLiRP acknowledges for the host
   and passes the bytes on afterwards: apishell-486dx2 "ended", 2026-11-17). Any context; GLOS's exit waits for
   it (kernel/dos/agent.c). */
int sshd_ending(void)
{
    int i;
    for (i = 0; i < NCONN; i++)
        if (conns[i].used && !conns[i].ssh_done && conns[i].ending)
            return 1;
    return 0;
}

/* Each turn of the net thread: output into TCP, and the closes. */
void sshd_net_poll(void)
{
    static u32 seen_turns, seen_at;
    static u8 said;
    int i, waiting = 0;
    parked_turn();                              /* (2026-12-18: a connection waiting for a slot to give way) */
    for (i = 0; i < NCONN; i++)
        waiting += conns[i].used && !conns[i].ssh_done;
    if (turns != seen_turns || !waiting) {
        if (said && turns != seen_turns)
            kprintf("GLOS-SSH turns again turns=%u\n", turns);
        seen_turns = turns, seen_at = timer_ticks(), said = 0;
    } else if (!said && timer_ticks() - seen_at > STUCK_TICKS) {
        said = 1;
        kprintf("GLOS-WARN ssh-stuck in=%s turns=%u slots=%d s=%u: new connections are refused until it goes on\n",
                ssh_in, turns, waiting, (timer_ticks() - seen_at) / 1024);
    }
    for (i = 0; i < NCONN; i++) {
        struct sconn *s = &conns[i];
        u8 chunk[1460];
        if (!s->used)
            continue;
        while (s->pcb && ring_used(&s->tx) && tcp_sndbuf(s->pcb) > 0) {
            u32 k = ring_used(&s->tx), room = tcp_sndbuf(s->pcb);
            if (k > sizeof chunk) k = sizeof chunk;
            if (k > room) k = room;
            u32 was = s->tx.tail;
            k = ring_get(&s->tx, chunk, k);
            if (tcp_write(s->pcb, chunk, (u16_t)k, TCP_WRITE_FLAG_COPY) != ERR_OK) {
                s->tx.tail = was;               /* (not taken: it stays in the ring for the next turn. TCP refuses
                                                   with room in its buffer when its queue of segments is full, as
                                                   it soon is with the cable link's small ones: the bytes were lost
                                                   and the connection stopped, 2026-11-13) */
                break;
            }
        }
        if (s->pcb)
            tcp_output(s->pcb);
        /* The ssh thread has let go, and its output is sent, or can't be: a connection lwIP has dropped (on_err:
           the peer's reset, a client killed with `glos log --follow` still writing) leaves no pcb to drain the
           ring by, and the slot was kept for ever: four such and every new connection refused, reason=busy
           (bench C, 2026-11-27, found by ROSS). What is left in the ring goes with it. */
        /* A session that is over may not keep its slot past LINGER for output nobody takes: a peer that closed its
           side and reads no more leaves tcp_sndbuf at 0 and the ring full for ever, its pcb still there (bench C,
           2026-11-27, ROSS: slots kept after graceful closes with `glos log --follow`'s bytes queued, then busy). */
        if (s->ssh_done && !s->done_at)
            s->done_at = timer_ticks() | 1;
        if (s->ssh_done && s->reset && s->pcb) {    /* (glos ssh reset: what it had queued goes, the client told at
                                                       once by a reset, not after LINGER) */
            tcp_arg(s->pcb, NULL);
            tcp_recv(s->pcb, NULL);
            tcp_sent(s->pcb, NULL);
            tcp_err(s->pcb, NULL);
            tcp_abort(s->pcb);
            s->pcb = NULL;
        }
        if (s->ssh_done && s->pcb && ring_used(&s->tx) && timer_ticks() - s->done_at > LINGER) {
            kprintf("GLOS-SSH freed slot=%u why=stuck-close bytes=%u\n", (u32)i, ring_used(&s->tx));
            tcp_arg(s->pcb, NULL);
            tcp_recv(s->pcb, NULL);
            tcp_sent(s->pcb, NULL);
            tcp_err(s->pcb, NULL);
            tcp_abort(s->pcb);
            s->pcb = NULL;
        }
        if (s->ssh_done && (!ring_used(&s->tx) || !s->pcb))
            slot_free(s);
    }
}

/* ---- the ssh thread's side */

static void *k_alloc(size_t n)
{
    void *p = kmalloc(n);
    if (p)
        memset(p, 0, n);
    return p;
}

static void k_free(void *p)
{
    if (p)
        kfree(p);
}

/* The ssh thread is every connection's: a wait here is all of theirs, the console's GLOS commands' too (they
   are run here: asks_turn), `glos ssh reset` among them. A client that takes nothing (stopped, its machine gone
   without a reset, a cable pulled) left it here for ever with its ring full: so a connection whose ring has had
   no room for SEND_STALL is closed, the rest of its output dropped. */
#define SEND_STALL (20 * 1024)

static void k_send(void *io, const uint8_t *d, uint32_t n)
{
    struct sconn *s = io;
    u32 since = timer_ticks();
    while (n && !s->net_closed) {
        u32 k = ring_put(&s->tx, d, n);
        d += k;
        n -= k;
        kick_net();
        if (k)
            since = timer_ticks();
        if (!n)
            break;
        if (timer_ticks() - since > SEND_STALL) {
            kprintf("GLOS-WARN ssh-send-stalled slot=%u left=%u: closed\n", (u32)(s - conns), n);
            s->stalled = 1;
            s->net_closed = 1;                  /* (finished by the next turn: its connection freed, its jobs
                                                   killed, as a client's own close) */
            break;
        }
        thread_wait(&sshq, timer_ticks() + 64); /* full: wait for the net thread to drain it */
    }
}

static void k_log(const char *fmt, ...)
{
    char line[200];
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    kvsnprintf(line, sizeof line, fmt, ap);
    __builtin_va_end(ap);
    kprintf("GLOS-SSH %s\n", line);
}

static void say(struct ssh_chan *ch, int stream, const char *s)
{
    ssh_chan_write(ch, stream, (const uint8_t *)s, (uint32_t)strlen(s));
}

/* A built-in that takes time, or has more to say than a channel buffers: its
   turn() is called on every turn of this thread, writes what the channel
   has room for, and returns 1 once it has ended the channel. */
#define ROOM 0x8000u                            /* output a channel may have waiting */
struct stream {
    struct ssh_chan *ch;                        /* 0: free */
    int (*turn)(struct ssh_chan *ch, void *arg);
    void (*drop)(void *arg);
    void *arg;
    u8 brk;                                     /* (C3b) Ctrl+C for it: a 03h on its channel, or typed at the shell
                                                   that asked for it (sshd_ask_break) */
    u8 go;                                      /* (DEFRAG) Enter for it, the same ways */
};
static struct stream streams[8];
static u32 stream_due;                          /* the tick a stream next wants a turn at whatever happens; 0: none */

static void stream_at(u32 tick)
{
    if (!tick)
        tick = 1;
    if (!stream_due || (s32)(tick - stream_due) < 0)
        stream_due = tick;
}

static int stream_add(struct ssh_chan *ch, int (*turn)(struct ssh_chan *, void *), void (*drop)(void *), void *arg)
{
    u32 i;
    for (i = 0; i < ARRAY_SIZE(streams) && streams[i].ch; i++) ;
    if (i == ARRAY_SIZE(streams))
        return -1;
    streams[i].turn = turn;
    streams[i].drop = drop;
    streams[i].arg = arg;
    streams[i].brk = 0;
    streams[i].go = 0;
    streams[i].ch = ch;
    return 0;
}

static int stream_broken(struct ssh_chan *ch)  /* (C3b) Ctrl+C has come for the stream on ch */
{
    u32 i;
    for (i = 0; i < ARRAY_SIZE(streams); i++)
        if (streams[i].ch == ch && streams[i].brk)
            return 1;
    return 0;
}

static void stream_break(struct ssh_chan *ch)
{
    u32 i;
    for (i = 0; i < ARRAY_SIZE(streams); i++)
        if (streams[i].ch == ch)
            streams[i].brk = 1;
    stream_at(timer_ticks());
}

static void stream_go(struct ssh_chan *ch)     /* (DEFRAG) Enter has come for the stream on ch */
{
    u32 i;
    for (i = 0; i < ARRAY_SIZE(streams); i++)
        if (streams[i].ch == ch)
            streams[i].go = 1;
    stream_at(timer_ticks());
}

static int stream_went(struct ssh_chan *ch)     /* Enter had come for it: taken */
{
    u32 i;
    for (i = 0; i < ARRAY_SIZE(streams); i++)
        if (streams[i].ch == ch && streams[i].go) {
            streams[i].go = 0;
            return 1;
        }
    return 0;
}

/* (DEFRAG) What a key typed at it is: 1 a stop (Esc alone, not a key's sequence; Q; Ctrl+C), 2 Enter, 0 nothing. */
static int defrag_key(const u8 *d, u32 n, u32 k)
{
    if (d[k] == 3 || d[k] == 'q' || d[k] == 'Q')
        return 1;
    if (d[k] == 0x1B)
        return k + 1 < n && (d[k + 1] == '[' || d[k + 1] == 'O') ? 0 : 1;
    return d[k] == '\r' || d[k] == '\n' ? 2 : 0;
}

static void streams_turn(void)
{
    u32 i;
    stream_due = 0;
    for (i = 0; i < ARRAY_SIZE(streams); i++)
        if (streams[i].ch && streams[i].turn(streams[i].ch, streams[i].arg)) {
            streams[i].drop(streams[i].arg);
            streams[i].ch = 0;
        }
}

static void streams_gone(struct ssh_chan *ch)
{
    u32 i;
    for (i = 0; i < ARRAY_SIZE(streams); i++)
        if (streams[i].ch == ch) {
            streams[i].drop(streams[i].arg);
            streams[i].ch = 0;
        }
}

/* glos shot's and glos rec's piece of a picture's file (SHOT_PIECE, 24 KB): one for both, from the heap the first
   time either is asked for and kept. Each turn fills it and writes or copies it out before it returns, and both
   turn on this thread alone. (Two static ones took 12 of the kernel image's 768 pages: its one page table; the
   diet, 2026-12-14.) */
static u8 *shot_buf;
/* A turn's encoding at most (ticks, ~100 ms): the rest at the next turns. A client that reads at once kept the
   whole picture one turn's (bench C's 486, 2026-12-17: 1280x720x24 encoded in 29 s, every other connection held:
   GLOS-WARN ssh-stuck in=streams). */
#define SHOT_TURN 102u

static u8 *shot_piece(void)
{
    if (!shot_buf)
        shot_buf = kmalloc(SHOT_PIECE);
    return shot_buf;
}

/* glos shot: the capture is the VM thread's (kernel/dos/shot.c); then the
   file, a piece at a time. */
static int shot_turn(struct ssh_chan *ch, void *arg)
{
    u8 *piece = shot_buf;                       /* (there: the command asked for it) */
    struct shot *sh = arg;
    int st = shot_poll(sh);
    u32 n = 1;
    if (!st)
        return 0;
    if (st < 0) {
        say(ch, 1, "glos shot: ");
        say(ch, 1, shot_why(sh));
        say(ch, 1, "\n");
        ssh_chan_exit(ch, 1);
        return 1;
    }
    {
        u32 t0 = timer_ticks();                 /* (a turn's encoding over a second: said, with why it may be) */
        while (ssh_chan_pending(ch) < ROOM && timer_ticks() - t0 < SHOT_TURN) {
            if (!(n = shot_read(sh, piece))) {
                ssh_chan_exit(ch, 0);
                break;
            }
            ssh_chan_write(ch, 0, piece, n);
        }
        if (timer_ticks() - t0 > 1024)
            kprintf("GLOS-SHOT slow step=encode ms=%u\n", (timer_ticks() - t0) * 1000 / 1024);
        return n ? 0 : 1;
    }
}

static void shot_drop(void *arg) { shot_free(arg); }

/* glos rec [--fps N] [--seconds S] (M10 step F, PRD D60): the desktop's frames while they change, at most N a
   second (10), for S seconds (until the client goes): each one "FRAME n ms bytes" and the PNG, the same bytes as
   glos shot's of that moment (its capture, its encoder); "END frames" at the end. tools/rec.py writes them out. */
struct rec {
    u32 every, until, t0, due, frames_seen, n;
    struct shot *sh;
    u8 *png;
    u32 len, room, at;
    int phase;                                  /* 0 waiting, 1 shooting, 2 sending */
};

static int rec_turn(struct ssh_chan *ch, void *arg)
{
    u8 *piece = shot_buf;                       /* (there: the command asked for it) */
    struct rec *r = arg;
    u32 now = timer_ticks(), n;
    char line[64];
    for (;;) {
        switch (r->phase) {
        case 0:
            if (r->until && (s32)(now - r->until) >= 0) {
                ksnprintf(line, sizeof line, "END %u\n", r->n);
                say(ch, 0, line);
                ssh_chan_exit(ch, 0);
                return 1;
            }
            if ((s32)(now - r->due) < 0 || desk_frames() == r->frames_seen) {
                stream_at(r->due);              /* (looked at again then) */
                return 0;
            }
            n = desk_frames();
            if (!(r->sh = shot_new(0, wake_ssh))) {
                stream_at(now + 8);             /* (no memory now: again soon, the frame still owed) */
                return 0;
            }
            r->frames_seen = n;
            r->len = 0;
            r->phase = 1;
            break;
        case 1: {
            int st = shot_poll(r->sh);
            if (!st)
                return 0;
            if (st < 0) {                       /* (no picture now: glos shot's captures held the VM thread past the
                                                   timeout, say; the frame still owed, at the next due) */
                kprintf("GLOS-REC retry frame=%u why=\"%s\"\n", r->n + 1, shot_why(r->sh));
                shot_free(r->sh);
                r->sh = 0;
                r->phase = 0;
                r->frames_seen = desk_frames() - 1;
                r->due = now + r->every;
                break;
            }
            {
                u32 t0 = timer_ticks();         /* (SHOT_TURN's bound: the frame goes on at the next turns) */
                for (n = 1; n && timer_ticks() - t0 < SHOT_TURN;) {
                    if (!(n = shot_read(r->sh, piece)))
                        break;
                    if (r->len + n > r->room) {
                        u32 room = (r->len + n) * 2;
                        u8 *p = kmalloc(room);
                        if (!p) {
                            shot_free(r->sh);
                            r->sh = 0;
                            say(ch, 1, "glos rec: no memory\n");
                            ssh_chan_exit(ch, 1);
                            return 1;
                        }
                        if (r->png) {
                            memcpy(p, r->png, r->len);
                            kfree(r->png);
                        }
                        r->png = p, r->room = room;
                    }
                    memcpy(r->png + r->len, piece, n);
                    r->len += n;
                }
                if (n)
                    return 0;
            }
            shot_free(r->sh);
            r->sh = 0;
            ksnprintf(line, sizeof line, "FRAME %u %u %u\n", ++r->n, (now - r->t0) * 1000 / 1024, r->len);
            say(ch, 0, line);
            r->at = 0;
            r->phase = 2;
            break;
        }
        case 2:
            while (r->at < r->len && ssh_chan_pending(ch) < ROOM) {
                n = r->len - r->at < SHOT_PIECE ? r->len - r->at : SHOT_PIECE;
                ssh_chan_write(ch, 0, r->png + r->at, n);
                r->at += n;
            }
            if (r->at < r->len)
                return 0;
            r->phase = 0;
            r->due += r->every;
            if ((s32)(now - r->due) > 0)
                r->due = now;
            break;
        }
    }
}

static void rec_drop(void *arg)
{
    struct rec *r = arg;
    if (r->sh)
        shot_free(r->sh);
    if (r->png)
        kfree(r->png);
    kfree(r);
}

static int number(const char **p, int *v);

static void rec_cmd(struct ssh_chan *ch, const char *args)
{
    struct rec *r = kmalloc(sizeof *r);
    u32 fps = 10, secs = 0;
    const char *p;
    int v;
    if ((p = strstr(args, "--fps ")) != 0) {
        p += 6;
        fps = number(&p, &v) == 0 ? (u32)v : 0;
    }
    if ((p = strstr(args, "--seconds ")) != 0) {
        p += 10;
        secs = number(&p, &v) == 0 ? (u32)v : 0;
    }
    if (!r || !shot_piece() || !fps || fps > 30) {
        if (r)
            kfree(r);
        say(ch, 1, !r || !shot_buf ? "glos rec: no memory\n" : "glos rec: --fps 1 to 30\n");
        ssh_chan_exit(ch, 1);
        return;
    }
    memset(r, 0, sizeof *r);
    r->every = 1024 / fps;
    r->t0 = r->due = timer_ticks();
    r->until = secs ? r->t0 + secs * 1024 : 0;
    r->frames_seen = desk_frames() - 1;         /* (the first frame at once: what is there now) */
    if (stream_add(ch, rec_turn, rec_drop, r) != 0) {
        kfree(r);
        say(ch, 1, "glos rec: busy\n");
        ssh_chan_exit(ch, 1);
    }
}

/* glos key, type and mouse (PRD §7.6): input into the program in front, as
   from the keyboard and the mouse (kernel/vm/vkbc.c), each event at its
   time from the command's start. */
enum { EV_DOWN, EV_UP, EV_MOUSE };
struct inev {
    u32 at;                                     /* ticks */
    u8 kind;
    int a, b, c;                                /* the key's code; the mouse's dx, dy, buttons (-1: as they are) */
};
struct input {
    u32 t0, n, i, max;
    u32 waiting;                                /* since when a key has waited for a slow app (0: none) */
    struct inev ev[1];
};
#define TAP 51                                  /* ticks a tapped key stays down: 50 ms, as 86Box's monitor */

static struct input *input_new(u32 max)
{
    struct input *in = kmalloc(sizeof *in + max * sizeof in->ev[0]);
    if (in) {
        in->n = in->i = in->waiting = 0;
        in->max = max;
    }
    return in;
}

/* An event into its place by time (those at the same time stay in the order given). */
static void input_add(struct input *in, u32 at, int kind, int a, int b, int c)
{
    u32 i;
    if (in->n >= in->max)
        return;
    for (i = in->n; i > 0 && in->ev[i - 1].at > at; i--)
        in->ev[i] = in->ev[i - 1];
    in->ev[i].at = at;
    in->ev[i].kind = (u8)kind;
    in->ev[i].a = a;
    in->ev[i].b = b;
    in->ev[i].c = c;
    in->n++;
}

static int input_turn(struct ssh_chan *ch, void *arg)
{
    struct input *in = arg;
    u32 now = timer_ticks();
    while (in->i < in->n && (s32)(now - (in->t0 + in->ev[in->i].at)) >= 0) {
        const struct inev *e = &in->ev[in->i];
        int r;
        if (e->kind != EV_MOUSE && vkbc_key_busy()) {   /* the app with the keyboard is far behind: a moment, */
            if (!in->waiting)                           /* ten seconds at most, then the key goes anyway */
                in->waiting = now | 1;
            if (now - in->waiting < 10240) {
                stream_at(now + 16);
                return 0;
            }
            kprintf("GLOS-WARN input-wait %s\n", desk_focus_line());
        }
        in->waiting = 0;
        r = e->kind == EV_MOUSE ? vkbc_mouse(e->a, e->b, e->c) : vkbc_key((u32)e->a, e->kind == EV_DOWN);
        if (r == -1) {                          /* the queue is full: when the program has read some */
            stream_at(now + 16);
            return 0;
        }
        if (r == -2) {
            say(ch, 1, "glos mouse: no program has the mouse on\n");
            ssh_chan_exit(ch, 1);
            return 1;
        }
        in->i++;
    }
    if (in->i == in->n) {
        ssh_chan_exit(ch, 0);
        return 1;
    }
    stream_at(in->t0 + in->ev[in->i].at);
    return 0;
}

static void input_drop(void *arg) { kfree(arg); }

/* A number (decimal, 0x hexadecimal, a minus sign) at *p, which moves past it: 0, or -1 if there is none. */
static int number(const char **p, int *v)
{
    const char *s = *p;
    int neg = *s == '-', n = 0, digits = 0;
    if (neg)
        s++;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        for (s += 2;; s++, digits++) {
            int d = *s >= '0' && *s <= '9' ? *s - '0' : (*s | 32) >= 'a' && (*s | 32) <= 'f' ? (*s | 32) - 'a' + 10 : -1;
            if (d < 0)
                break;
            n = n * 16 + d;
        }
    } else {
        for (; *s >= '0' && *s <= '9'; s++, digits++)
            n = n * 10 + (*s - '0');
    }
    if (!digits)
        return -1;
    *v = neg ? -n : n;
    *p = s;
    return 0;
}

/* Seconds with a fraction ("1.25") as ticks. */
static int seconds(const char **p, u32 *ticks)
{
    const char *s = *p;
    u32 whole = 0, frac = 0, scale = 1, digits = 0;
    for (; *s >= '0' && *s <= '9'; s++, digits++)
        whole = whole * 10 + (u32)(*s - '0');
    if (*s == '.')
        for (s++; *s >= '0' && *s <= '9'; s++, digits++)
            if (scale < 1000) {
                frac = frac * 10 + (u32)(*s - '0');
                scale *= 10;
            }
    if (!digits || whole > 3600)
        return -1;
    *ticks = whole * 1024 + frac * 1024 / scale;
    *p = s;
    return 0;
}

/* glos key's list, Loop A's --keys (MGA-Glide's tools/loopa/run.py): items
   SECONDS:CODE[:down|up] and SECONDS:mouse:DX:DY[:BUTTONS] with commas
   between; the SECONDS: may be left out (now). A code is the key's set 1
   make code, 100h and above for the keys with an E0 prefix; without down
   or up it is a tap. 0, or the item that makes no sense. */
static const char *input_parse(struct input *in, const char *p)
{
    while (*p) {
        const char *item = p, *q;
        u32 at = 0;
        int code, dx, dy, buttons = -1;
        for (q = p; *q && *q != ',' && *q != ':'; q++) ;
        if (*q == ':' && strncmp(p, "mouse", 5) && (q[1] < 'a' || q[1] == 'm')) {   /* SECONDS: first */
            if (seconds(&p, &at) != 0 || *p++ != ':')
                return item;
        }
        if (!strncmp(p, "mouse:", 6)) {
            p += 6;
            if (number(&p, &dx) != 0 || *p++ != ':' || number(&p, &dy) != 0)
                return item;
            if (*p == ':' && (p++, number(&p, &buttons) != 0))
                return item;
            input_add(in, at, EV_MOUSE, dx, dy, buttons);
        } else {
            if (number(&p, &code) != 0 || code < 1 || code > 0x1FF || (code & 0x80))
                return item;
            if (!strncmp(p, ":down", 5)) {
                p += 5;
                input_add(in, at, EV_DOWN, code, 0, 0);
            } else if (!strncmp(p, ":up", 3)) {
                p += 3;
                input_add(in, at, EV_UP, code, 0, 0);
            } else {
                if (!strncmp(p, ":tap", 4))
                    p += 4;
                input_add(in, at, EV_DOWN, code, 0, 0);
                input_add(in, at + TAP, EV_UP, code, 0, 0);
            }
        }
        if (*p == ',')
            p++;
        else if (*p)
            return item;
    }
    return 0;
}

/* glos type's text: each character a key of the keyboard's layout ([region] layout: keymap.h), 40 ticks apart,
   Shift or AltGr held round it where the layout wants them; \n, \t, \e, \b and \\ as in C; UTF-8 for the
   characters past ASCII (the pound sign on a British keyboard). 0, or the character without a key. */
static const char *type_parse(struct input *in, const char *p)
{
    int layout = kcfg_layout();
    u32 at = 0;
    for (; *p; p++, at += 40) {
        const char *from = p;
        u32 c = (u8)*p, key;
        int held = 0;
        if (c == '\\' && p[1]) {
            p++;
            c = *p == 'n' ? 13 : *p == 't' ? '\t' : *p == 'e' ? 27 : *p == 'b' ? '\b' : (u8)*p;
        } else if (c == '\n') {
            c = 13;
        } else if ((c & 0xE0) == 0xC0 && ((u8)p[1] & 0xC0) == 0x80) {
            c = (c & 0x1F) << 6 | ((u8)p[1] & 0x3F);
            p++;
        } else if ((c & 0xF0) == 0xE0 && ((u8)p[1] & 0xC0) == 0x80 && ((u8)p[2] & 0xC0) == 0x80) {
            c = (c & 0x0F) << 12 | ((u32)((u8)p[1] & 0x3F) << 6) | ((u8)p[2] & 0x3F);
            p += 2;
        }
        if (!(key = keymap_key(layout, c, &held)))
            return from;
        if (held & 1)
            input_add(in, at, EV_DOWN, 0x2A, 0, 0);
        if (held & 2)
            input_add(in, at, EV_DOWN, 0x138, 0, 0);
        input_add(in, at + 5, EV_DOWN, key, 0, 0);
        input_add(in, at + 20, EV_UP, key, 0, 0);
        if (held & 2)
            input_add(in, at + 25, EV_UP, 0x138, 0, 0);
        if (held & 1)
            input_add(in, at + 25, EV_UP, 0x2A, 0, 0);
    }
    return 0;
}

/* glos config [get SECTION KEY | set SECTION KEY VALUE | unset SECTION KEY | describe SECTION KEY | sections]
   (M9; docs/milestones-m9.md step B): GLOS.CFG's settings as the kernel keeps them. A program's section is
   program:NAME.EXT. With no word: where the file stands, then every setting. */
/* (glos config's words, sections and keys in any case: CONFIG SET at a DOS prompt comes in capitals, and the
   word "SET" changed nothing, 2026-11-29; a value stays as typed) */
static int word_is(const char *w, u32 n, const char *lit)
{
    u32 i;
    for (i = 0; i < n && lit[i]; i++)
        if ((w[i] >= 'A' && w[i] <= 'Z' ? w[i] + 32 : w[i]) != lit[i])
            return 0;
    return i == n && !lit[i];
}

/* (Display modes M5) glos display modes | add WxH[@HZ] [cvt|rb|rb2|gtf|dmt|native] | remove WxH[@HZ] | reset: the
   modes with their kinds and refresh; a detailed resolution added to the EDID GLOS reads (written as the override,
   EDID\MMMPPPP.BIN, as Custom Resolutions writes it), one taken out (every listing of the size), the override taken
   away. The shell's DISPLAY MODES, ADD, REMOVE, RESET. 1 if it was one of these (answered). */
static int display_m5(struct ssh_chan *ch, const char *arg)
{
    static const char *const kinds[] = { "bios", "native", "monitor", "custom", "standard", "quarter" };
    static const char *const ways[] = { "cvt", "rb", "rb2", "gtf", "dmt", "native" };
    char q[64], b[160];
    u32 i, n, from, product, changed = 0;
    int w = 0, h = 0, hz = 0, way = -1, r;
    const char *p;
    for (i = 0; arg[i] && i < sizeof q - 1; i++)
        q[i] = (char)(arg[i] >= 'A' && arg[i] <= 'Z' ? arg[i] + 32 : arg[i]);
    q[i] = 0;
    if (!strcmp(q, "modes")) {
        struct display_mode *m = kmalloc(DISPLAY_MODES * sizeof *m);
        int k = m ? display_modes(m, DISPLAY_MODES) : -1;
        for (i = 0; k > 0 && i < (u32)k; i++) {
            n = (u32)ksnprintf(b, sizeof b, "%ux%ux%u %s", m[i].w, m[i].h, m[i].bits,
                               kinds[m[i].kind < 6 ? m[i].kind : 0]);
            if (m[i].mhz)
                n += (u32)ksnprintf(b + n, sizeof b - n, " %u.%03uHz", m[i].mhz / 1000, m[i].mhz % 1000);
            n += (u32)ksnprintf(b + n, sizeof b - n, "%s%s%s%s\n", (m[i].flags & DISPLAY_MODE_OWN) ? " own" : "",
                                (m[i].flags & DISPLAY_MODE_ZOOM) ? " zoom" : "",
                                (m[i].flags & DISPLAY_MODE_DRAWN) ? " drawn" : "",
                                (m[i].flags & DISPLAY_MODE_CENTRED) ? " centred" : "");
            ssh_chan_write(ch, 0, (const uint8_t *)b, n);
        }
        kfree(m);
        if (k < 0)
            say(ch, 1, "glos display: the modes aren't known yet (a session has the system VM)\n");
        ssh_chan_exit(ch, k < 0 ? 1 : 0);
        return 1;
    }
    if (!strcmp(q, "reset")) {
        r = display_edid_set(0, 0, &changed);
        ksnprintf(b, sizeof b, r ? "glos display: the override couldn't be taken away (%d)\n"
                                 : "display reset changed=%u\n", r ? r : (int)changed);
        say(ch, r ? 1 : 0, b);
        ssh_chan_exit(ch, r ? 1 : 0);
        return 1;
    }
    if (strncmp(q, "add ", 4) && strncmp(q, "remove ", 7))
        return 0;
    p = q + (q[0] == 'a' ? 4 : 7);
    while (*p == ' ')
        p++;
    if (number(&p, &w) != 0 || *p++ != 'x' || number(&p, &h) != 0 || (*p == '@' && (p++, number(&p, &hz) != 0)))
        w = 0;
    while (*p == ' ')
        p++;
    for (i = 0; *p && i < 6; i++)
        if (!strcmp(p, ways[i]))
            way = (int)i;
    if (!w || w > 4095 || h <= 0 || h > 4095 || hz < 0 || hz > 240 || (*p && way < 0) || (q[0] == 'r' && *p)) {
        say(ch, 1, "glos display: usage: glos display add WxH[@HZ] [cvt|rb|rb2|gtf|dmt|native] | remove WxH[@HZ]"
                   " | modes | reset\n");
        ssh_chan_exit(ch, 2);                   /* (2: how it was asked; 1: it couldn't be done) */
        return 1;
    }
    {
        struct edid_edit *ed = kmalloc(sizeof *ed);
        u8 *raw = kmalloc(4 * EDID_BLOCK);
        char maker[4], file[4];
        struct hal_timing t;
        int why = 0, len;
        if (!ed || !raw) {
            kfree(ed);
            kfree(raw);
            say(ch, 1, "glos: no memory\n");
            ssh_chan_exit(ch, 1);
            return 1;
        }
        n = display_edid_get(0, raw, 4 * EDID_BLOCK, &from, maker, &product, file, 0);
        if (!n || edid_edit_load(ed, raw, n) != 0)
            edid_edit_new(ed, maker[0] ? maker : "GLS", (u16)product, 1);
        if (q[0] == 'a') {
            if (!hz)
                hz = 60;
            if (way < 0)                        /* (a digital monitor: reduced blanking; an analogue one: CVT's) */
                way = (ed->base[20] & 0x80) ? 1 : 0;
            r = way <= 2 ? hal_timing_cvt((u32)w, (u32)h, (u32)hz, way == 0 ? HAL_CVT : way == 1 ? HAL_CVT_RB : HAL_CVT_RB2, &t)
              : way == 3 ? hal_timing_gtf((u32)w, (u32)h, (u32)hz, &t)
              : way == 4 ? hal_timing_dmt((u32)w, (u32)h, (u32)hz, 0, &t)
              : ed->ndetailed ? hal_timing_native((u32)w, (u32)h, (u32)hz, &ed->detailed[0], &t) : -1;
            if (r != 0) {
                ksnprintf(b, sizeof b, "glos display: no %s timing for %ux%u at %u Hz\n", ways[way], w, h, hz);
                r = 2;
            } else if (edid_edit_add(ed, &t) != 0) {
                ksnprintf(b, sizeof b, "glos display: no room for it in the EDID (%s)\n", edid_edit_why(EDID_ED_E_EXT_ROOM));
                r = 1;
            }
        } else {
            r = edid_edit_remove(ed, (u32)w, (u32)h, (u32)hz * 1000u) ? 0 : 1;
            if (r)
                ksnprintf(b, sizeof b, "glos display: the EDID lists no %ux%u%s\n", w, h, hz ? " at that rate" : "");
        }
        if (!r && (len = edid_edit_save(ed, raw, 4 * EDID_BLOCK, &why)) < 0) {
            ksnprintf(b, sizeof b, "glos display: %s\n", edid_edit_why(why));
            r = 1;
        }
        if (!r) {
            r = display_edid_set(raw, (u32)len, &changed);
            if (r)
                ksnprintf(b, sizeof b, "glos display: the override couldn't be written (%d)\n", r);
            else if (q[0] == 'a')
                ksnprintf(b, sizeof b, "display added %ux%u@%u.%03u pclk=%u total=%ux%u way=%s bytes=%d changed=%u\n",
                          t.h_active, t.v_active, hal_timing_mhz(&t) / 1000, hal_timing_mhz(&t) % 1000, t.pclk_khz,
                          hal_timing_htotal(&t), hal_timing_vtotal(&t), ways[way], len, changed);
            else
                ksnprintf(b, sizeof b, "display removed %ux%u bytes=%d changed=%u\n", w, h, len, changed);
            r = r ? 1 : 0;
        }
        kfree(ed);
        kfree(raw);
        say(ch, r ? 1 : 0, b);
        ssh_chan_exit(ch, r);
    }
    return 1;
}

static void config_cmd(struct ssh_chan *ch, const char *arg)
{
    static const char *const when[] = { "now", "restart", "program", "desktop", "app" };
    char sec[48], key[32], *b = kmalloc(0x6000), why[160];
    const char *p = arg, *val;
    u32 i, n;
    int r;
    if (!b) {
        say(ch, 1, "glos: no memory\n");
        ssh_chan_exit(ch, 1);
        return;
    }
    while (*p == ' ')
        p++;
    if (!*p) {
        n = kcfg_stat(b, 0x6000);
        n += kcfg_list(b + n, 0x6000 - n);
        ssh_chan_write(ch, 0, (const uint8_t *)b, n);
        ssh_chan_exit(ch, 0);
        kfree(b);
        return;
    }
    if (word_is(p, (u32)strlen(p), "sections")) {
        ssh_chan_write(ch, 0, (const uint8_t *)b, kcfg_sections(b, 0x6000));
        ssh_chan_exit(ch, 0);
        kfree(b);
        return;
    }
    {                                           /* WORD SECTION KEY [VALUE] */
        const char *w = p;
        while (*p && *p != ' ')
            p++;
        n = (u32)(p - w);
        while (*p == ' ')
            p++;
        for (i = 0; *p && *p != ' ' && i < sizeof sec - 1; p++, i++) {    /* (a program's name keeps its case) */
            int lower = *p >= 'A' && *p <= 'Z' && !(i >= 8 && !strncmp(sec, "program ", 8));
            sec[i] = *p == ':' ? ' ' : lower ? (char)(*p + 32) : *p;
        }
        sec[i] = 0;
        while (*p == ' ')
            p++;
        for (i = 0; *p && *p != ' ' && i < sizeof key - 1; p++)
            key[i++] = *p >= 'A' && *p <= 'Z' && strcmp(sec, "open") ? *p + 32 : *p;    /* ([open]'s keys are
                                                   extensions, kept as typed: .TXT stays .TXT, gate 3's config) */
        key[i] = 0;
        while (*p == ' ')
            p++;
        val = p;
        if (!sec[0] || !key[0] || !cfg_find(sec, key)) {
            say(ch, 1, "glos config: no such setting\n");
            ssh_chan_exit(ch, 2);
        } else if (word_is(w, n, "get")) {
            kcfg_get_file(sec, key, b, 0x6000);  /* (GLOS.CFG's: what F8's start set aside is said at start) */
            n = strlen(b);
            b[n++] = '\n';
            ssh_chan_write(ch, 0, (const uint8_t *)b, n);
            ssh_chan_exit(ch, 0);
        } else if (word_is(w, n, "set") || word_is(w, n, "unset")) {
            r = kcfg_set(sec, key, (w[0] | 32) == 's' ? val : 0, why, sizeof why);
            if (r < 0) {
                ksnprintf(b, 0x6000, "glos config: %s\n", why);
                say(ch, 1, b);
                ssh_chan_exit(ch, 1);
            } else {
                ksnprintf(b, 0x6000, "ok %s\n", when[r]);
                say(ch, 0, b);
                ssh_chan_exit(ch, 0);
            }
        } else if (word_is(w, n, "describe")) {
            const struct cfg_key *k = cfg_find(sec, key);
            static const char *const kind[] = { "?", "choice", "number", "text", "mode", "path", "blaster", "env" };
            n = (u32)ksnprintf(b, 0x6000, "[%s] %s: %s; %s%s%s; default \"%s\"; takes effect %s\n", sec, key, k->desc,
                               kind[k->type], k->choices ? " " : "", k->choices ? k->choices : "", k->def, when[k->when]);
            ssh_chan_write(ch, 0, (const uint8_t *)b, n);
            ssh_chan_exit(ch, 0);
        } else {
            say(ch, 1, "glos config: usage: glos config [get|set|unset|describe SECTION KEY [VALUE] | sections]\n");
            ssh_chan_exit(ch, 2);
        }
    }
    kfree(b);
}

/* glos key LIST, glos type TEXT, glos mouse DX DY [BUTTONS]. */
static void input_cmd(struct ssh_chan *ch, const char *cmd)
{
    const char *arg = cmd + (cmd[5] == 'k' ? 9 : cmd[5] == 't' ? 10 : 11), *bad = 0;
    const char *what = cmd[5] == 'k' ? "key" : cmd[5] == 't' ? "type" : "mouse";
    struct input *in = strlen(arg) > 2000 ? 0 : input_new(cmd[5] == 't' ? (u32)strlen(arg) * 6 + 1 : (u32)strlen(arg) + 2);
    int dx, dy, buttons = -1;
    if (!in) {
        say(ch, 1, "glos: no memory\n");
        ssh_chan_exit(ch, 1);
        return;
    }
    if (cmd[5] == 'k') {
        bad = input_parse(in, arg);
    } else if (cmd[5] == 't') {
        bad = type_parse(in, arg);
    } else {
        const char *p = arg;
        if (number(&p, &dx) != 0 || *p++ != ' ' || number(&p, &dy) != 0 || (*p == ' ' && (p++, number(&p, &buttons) != 0))
            || *p)
            bad = arg;
        else
            input_add(in, 0, EV_MOUSE, dx, dy, buttons);
    }
    if (bad || !in->n) {
        say(ch, 1, "glos ");
        say(ch, 1, what);
        say(ch, 1, bad ? ": not understood: " : ": nothing to do");
        say(ch, 1, bad ? bad : "");
        say(ch, 1, "\n");
        ssh_chan_exit(ch, 2);
        kfree(in);
        return;
    }
    in->t0 = timer_ticks();
    if (stream_add(ch, input_turn, input_drop, in) != 0) {
        say(ch, 1, "glos: busy\n");
        ssh_chan_exit(ch, 1);
        kfree(in);
    }
}

/* glos net resolve NAME (M10): its address, as GLOS's resolver finds it (DHCP's servers), within 10 s. */
struct resolve {
    int look;
    u32 until;
};

static int resolve_turn(struct ssh_chan *ch, void *arg)
{
    struct resolve *r = arg;
    char b[48];
    u8 ip[4];
    int st = net_lookup_poll(r->look, ip);
    if (st == 0 && (s32)(timer_ticks() - r->until) < 0) {
        stream_at(timer_ticks() + 32);
        return 0;
    }
    if (st == 1) {
        ksnprintf(b, sizeof b, "%u.%u.%u.%u\n", ip[0], ip[1], ip[2], ip[3]);
        say(ch, 0, b);
        ssh_chan_exit(ch, 0);
    } else {
        if (st == 0)
            net_lookup_drop(r->look);
        say(ch, 1, "glos net: no such name\n");
        ssh_chan_exit(ch, 1);
    }
    return 1;
}

/* ---- (C3a, docs/v1/cli.md) the network from the command line: IPCONFIG [/ALL | /RENEW | /RELEASE | /SET ...],
   ip addr [show | add A/NN | del A/NN], ifconfig, HOSTNAME [name]; each by its Windows name and its Linux one
   (the shell's own commands: kernel/shell/shsess.c). Changes go to GLOS.CFG's [net] (saved), whose hook applies
   them at once (net.c); /RENEW and /RELEASE are not saved, as Windows' aren't. */

static void plain_drop(void *arg);
static void tab_out(struct ssh_chan *ch, int which, int a, int b, int c, int d);     /* (C3c) */
static void ip_route_cmd(struct ssh_chan *ch, const char *a);                        /* (C3c) */
static void route_out(struct ssh_chan *ch, int linux_words);

static int arg_is(const char *a, const char *w)  /* (a switch or a word, in any case, / or -) */
{
    if (*a == '/' || *a == '-')
        a++;
    for (; *a && *a != ' ' && *w; a++, w++)
        if ((*a >= 'A' && *a <= 'Z' ? *a + 32 : *a) != *w)
            return 0;
    return !*w && (!*a || *a == ' ');
}

static const char *next_word(const char *a)
{
    while (*a && *a != ' ')
        a++;
    while (*a == ' ')
        a++;
    return a;
}

/* which: 0 IPCONFIG, 1 IPCONFIG /ALL, 2 ip addr, 3 ifconfig */
static void net_show(struct ssh_chan *ch, int which, int code)
{
    struct ipc_view v;
    char *b = kmalloc(2048);
    int n;
    if (!b || net_view(&v) != 0) {
        say(ch, 1, b ? "no network card\n" : "no memory\n");
        ssh_chan_exit(ch, 1);
        if (b)
            kfree(b);
        return;
    }
    n = which < 2 ? ipc_ipconfig(&v, which, b, 2048) : which == 2 ? ipc_ip_addr(&v, b, 2048) : ipc_ifconfig(&v, b, 2048);
    ssh_chan_write(ch, 0, (const uint8_t *)b, (u32)n);
    kfree(b);
    ssh_chan_exit(ch, code);
}

struct renew_wait {
    u32 until;
};

static int renew_turn(struct ssh_chan *ch, void *arg)   /* IPCONFIG /RENEW: DHCP's answer, within 10 s */
{
    struct renew_wait *r = arg;
    struct ipc_view v;
    int got = net_view(&v) == 0 && v.up && v.bound;
    if (!got && (s32)(timer_ticks() - r->until) < 0) {
        stream_at(timer_ticks() + 64);
        return 0;
    }
    if (!got)
        say(ch, 1, "IPCONFIG: no answer from a DHCP server: the request timed out\n");
    net_show(ch, 0, got ? 0 : 1);
    return 1;
}

/* A [net] setting set, as CONFIG SET sets it (saved; applied at once). 0, or -1 said. */
static int net_set(struct ssh_chan *ch, const char *who, const char *key, const char *value)
{
    char why[160], b[200];
    if (kcfg_set("net", key, value, why, sizeof why) < 0) {
        ksnprintf(b, sizeof b, "%s: %s: %s\n", who, key, why);
        say(ch, 1, b);
        ssh_chan_exit(ch, 1);
        return -1;
    }
    return 0;
}

static void ipconfig_cmd(struct ssh_chan *ch, const char *a)
{
    if (!*a || arg_is(a, "all")) {
        net_show(ch, *a != 0, 0);
    } else if (arg_is(a, "renew") || arg_is(a, "release")) {
        int r = net_dhcp(arg_is(a, "renew"));
        struct renew_wait *w;
        if (r == -2) {
            say(ch, 1, "IPCONFIG: the address is set by hand ([net] address): IPCONFIG /SET DHCP first\n");
            ssh_chan_exit(ch, 1);
        } else if (r < 0) {
            say(ch, 1, "IPCONFIG: no network card\n");
            ssh_chan_exit(ch, 1);
        } else if (!arg_is(a, "renew")) {
            net_show(ch, 0, 0);
        } else if (!(w = kmalloc(sizeof *w)) || (w->until = timer_ticks() + 10 * 1024,
                                                 stream_add(ch, renew_turn, plain_drop, w) != 0)) {
            if (w)
                kfree(w);
            net_show(ch, 0, 0);
        }
    } else if (arg_is(a, "set")) {
        /* /SET DHCP, or /SET ADDRESS/NN [GATEWAY [DNS [DNS]]]: the gateway and the name servers first, the address
           last, so that it is applied with them */
        const char *p = next_word(a);
        char addr[40], gw[20] = "", dns[40] = "";
        int i, k;
        if (arg_is(p, "dhcp")) {
            if (net_set(ch, "IPCONFIG", "gateway", "") || net_set(ch, "IPCONFIG", "dns", "")
                || net_set(ch, "IPCONFIG", "address", "dhcp"))
                return;
        } else {
            for (i = 0; p[i] && p[i] != ' ' && i < (int)sizeof addr - 1; i++)
                addr[i] = p[i];
            addr[i] = 0;
            p = next_word(p);
            for (i = 0; p[i] && p[i] != ' ' && i < (int)sizeof gw - 1; i++)
                gw[i] = p[i];
            gw[i] = 0;
            p = next_word(p);
            for (k = 0; p[k] && k < (int)sizeof dns - 1; k++)
                dns[k] = p[k];
            dns[k] = 0;
            if (!addr[0]) {
                say(ch, 1, "IPCONFIG /SET DHCP, or IPCONFIG /SET ADDRESS/NN [GATEWAY [DNS [DNS]]]\n");
                ssh_chan_exit(ch, 1);
                return;
            }
            if (net_set(ch, "IPCONFIG", "gateway", gw) || net_set(ch, "IPCONFIG", "dns", dns)
                || net_set(ch, "IPCONFIG", "address", addr))
                return;
        }
        say(ch, 0, "IPCONFIG: set, and saved in GLOS.CFG ([net])\n");
        ssh_chan_exit(ch, 0);
    } else {
        say(ch, 1, "IPCONFIG [/ALL | /RENEW | /RELEASE | /SET DHCP | /SET ADDRESS/NN [GATEWAY [DNS [DNS]]]]\n");
        ssh_chan_exit(ch, 1);
    }
}

static void ip_cmd(struct ssh_chan *ch, const char *a)
{
    const char *p = next_word(a);
    char addr[40];
    int i;
    if (arg_is(a, "neigh") || arg_is(a, "n") || arg_is(a, "neighbour") || arg_is(a, "neighbor")) {
        if (arg_is(p, "flush")) {               /* (ip neigh flush all, or dev eth0: the cache emptied) */
            if (net_arp_clear() != 0)
                say(ch, 1, "no network card\n");
            ssh_chan_exit(ch, 0);
        } else {
            tab_out(ch, 1, 0, 0, 0, 0);
        }
    } else if (arg_is(a, "route") || arg_is(a, "r") || arg_is(a, "ro")) {
        ip_route_cmd(ch, p);
    } else if (!arg_is(a, "addr") && !arg_is(a, "a") && !arg_is(a, "address")) {
        say(ch, 1, "ip addr [show | add ADDRESS/NN | del ADDRESS/NN], ip neigh [show | flush all], ip route [show | add "
                   "NET/NN via ROUTER | del NET/NN]\n");
        ssh_chan_exit(ch, 1);
    } else if (!*p || arg_is(p, "show") || arg_is(p, "list")) {
        net_show(ch, 2, 0);
    } else if (arg_is(p, "add") || arg_is(p, "del") || arg_is(p, "delete")) {
        int add = arg_is(p, "add");
        p = next_word(p);
        for (i = 0; p[i] && p[i] != ' ' && i < (int)sizeof addr - 1; i++)
            addr[i] = p[i];
        addr[i] = 0;
        if (cfg_ip4_net(addr, 0, 0) <= 0) {
            say(ch, 1, "ip addr: an address with its network's size (192.168.1.50/24)\n");
            ssh_chan_exit(ch, 1);
        } else if (!net_set(ch, "ip", "address", add ? addr : "none")) {
            ssh_chan_exit(ch, 0);
        }
    } else {
        say(ch, 1, "ip addr [show | add ADDRESS/NN | del ADDRESS/NN]\n");
        ssh_chan_exit(ch, 1);
    }
}

static void hostname_cmd(struct ssh_chan *ch, const char *a)
{
    char b[40];
    if (!*a) {
        u32 n;
        kcfg_get("net", "hostname", b, sizeof b - 1);
        n = (u32)strlen(b);
        b[n++] = '\n', b[n] = 0;
        say(ch, 0, b);
        ssh_chan_exit(ch, 0);
    } else if (!net_set(ch, "HOSTNAME", "hostname", a)) {
        ssh_chan_exit(ch, 0);
    }
}

/* ---- (C3b, docs/v1/cli.md) PING, TRACERT and traceroute: ICMP echoes (kernel/net/ping.c), one at a time, each
   answered or given up on before the next; their lines as Windows' PING and TRACERT and Linux's traceroute print
   them (kernel/net/pingfmt.c). PING is Windows' (its name is DOS's: the owner's rule, where a Linux name clashes
   DOS's keeps it), with Linux's -c, -s and -W taken too. Ctrl+C (a 03h on the channel, or typed at the shell that
   asked) ends one with its summary. Times are the kernel's ticks (1/1024 s). */

enum { PG_PING, PG_TRACERT, PG_TRACEROUTE };

struct pinger {
    struct net_ping *p;
    int look;                                   /* a name's lookup under way, or -1 */
    char name[64];
    u32 ip;
    u8 mode, forever, waiting, headed;
    u32 count, size, timeout, sent, got, min, max, sum;     /* (timeout in ticks; min, max and sum in ms) */
    u16 seq;
    u32 sent_at, next_at;
    u8 hop, probe, hops, reached, ttl;
    long us[3];
    unsigned long from[3];
};

static void pinger_drop(void *arg)
{
    struct pinger *g = arg;
    net_ping_close(g->p);
    kfree(g);
}

static void pg_say(struct ssh_chan *ch, int n, const char *b)
{
    ssh_chan_write(ch, 0, (const uint8_t *)b, (uint32_t)n);
}

static void pg_head(struct ssh_chan *ch, struct pinger *g)
{
    char b[200];
    g->headed = 1;
    if (g->mode == PG_PING)
        pg_say(ch, pf_ping_head(b, sizeof b, g->name, g->ip, g->size), b);
    else if (g->mode == PG_TRACERT)
        pg_say(ch, pf_tracert_head(b, sizeof b, g->name, g->ip, g->hops), b);
    else
        pg_say(ch, pf_traceroute_head(b, sizeof b, g->name, g->ip, g->hops, 60), b);
}

static int pg_end(struct ssh_chan *ch, struct pinger *g, int broken)
{
    char b[300];
    if (g->mode == PG_PING) {
        pg_say(ch, pf_ping_stats(b, sizeof b, g->ip, g->sent, g->got, g->min, g->max, g->sum), b);
        if (broken)
            say(ch, 0, "Control-C\n");
        ssh_chan_exit(ch, g->got ? 0 : 1);
    } else {
        if (g->mode == PG_TRACERT)
            pg_say(ch, pf_tracert_done(b, sizeof b), b);
        ssh_chan_exit(ch, g->reached ? 0 : 1);
    }
    return 1;
}

static void pg_hop_done(struct ssh_chan *ch, struct pinger *g)
{
    char b[300];
    unsigned long who = 0;
    int i;
    for (i = 0; i < 3; i++)
        if (g->us[i] >= 0)
            who = g->from[i];
    if (g->mode == PG_TRACERT)
        pg_say(ch, pf_tracert_hop(b, sizeof b, g->hop, g->us, who), b);
    else
        pg_say(ch, pf_traceroute_hop(b, sizeof b, g->hop, g->us, g->from), b);
}

static int ping_turn(struct ssh_chan *ch, void *arg)
{
    struct pinger *g = arg;
    struct net_ping_reply r;
    u32 now = timer_ticks();
    char b[300];
    if (g->look >= 0) {                         /* the name being looked up */
        u8 ip[4];
        int k = net_lookup_poll(g->look, ip);
        if (!k) {
            if (stream_broken(ch)) {
                say(ch, 0, "Control-C\n");
                ssh_chan_exit(ch, 1);
                return 1;
            }
            stream_at(now + 32);
            return 0;
        }
        g->look = -1;
        if (k < 0) {
            ksnprintf(b, sizeof b, g->mode == PG_PING ? "Ping request could not find host %s. Please check the name "
                      "and try again.\n" : g->mode == PG_TRACERT ? "Unable to resolve target system name %s.\n"
                      : "%s: Name or service not known\n", g->name);
            say(ch, 1, b);
            ssh_chan_exit(ch, 1);
            return 1;
        }
        g->ip = ip[0] | (u32)ip[1] << 8 | (u32)ip[2] << 16 | (u32)ip[3] << 24;
    }
    if (!g->headed)
        pg_head(ch, g);
    if (stream_broken(ch))
        return pg_end(ch, g, 1);
    while (net_ping_take(g->p, &r)) {
        long us = (long)((r.at - g->sent_at) * 15625u / 16u);  /* (ticks of 1/1024 s, as microseconds) */
        if (!g->waiting || r.seq != g->seq)
            continue;                           /* (a late answer to an echo given up on) */
        g->waiting = 0;
        if (g->mode == PG_PING) {
            if (r.kind == NET_PING_REPLY) {
                u32 ms = (u32)us / 1000;
                g->got++;
                g->min = g->got == 1 || ms < g->min ? ms : g->min;
                g->max = ms > g->max ? ms : g->max;
                g->sum += ms;
                pg_say(ch, pf_ping_reply(b, sizeof b, r.from, r.bytes, (unsigned long)us, r.ttl), b);
            } else if (r.kind == NET_PING_EXPIRED) {
                pg_say(ch, pf_ping_expired(b, sizeof b, r.from), b);
            } else {
                pg_say(ch, pf_ping_unreachable(b, sizeof b, r.from, r.code), b);
            }
            g->next_at = g->sent_at + 1024;     /* (the next a second after this one went) */
        } else {
            g->us[g->probe] = us;
            g->from[g->probe] = r.from;
            g->reached |= r.kind == NET_PING_REPLY || (r.kind == NET_PING_UNREACHABLE && r.from == g->ip);
            g->probe++;
            g->next_at = now;
        }
    }
    if (g->waiting && now - g->sent_at >= g->timeout) {     /* nothing in time */
        g->waiting = 0;
        if (g->mode == PG_PING) {
            pg_say(ch, pf_ping_timeout(b, sizeof b), b);
            g->next_at = now;
        } else {
            g->us[g->probe] = -1;
            g->from[g->probe] = 0;
            g->probe++;
            g->next_at = now;
        }
    }
    if (g->mode != PG_PING && !g->waiting && g->probe == 3) {     /* a hop's three probes: its line */
        pg_hop_done(ch, g);
        if (g->reached || g->hop >= g->hops)
            return pg_end(ch, g, 0);
        g->hop++;
        g->probe = 0;
    }
    if (!g->waiting && (s32)(now - g->next_at) >= 0) {
        if (g->mode == PG_PING && !g->forever && g->sent >= g->count)
            return pg_end(ch, g, 0);
        g->seq++;
        g->sent_at = timer_ticks();
        if (net_ping_send(g->p, g->ip, g->seq, g->mode == PG_PING ? g->size : 32,
                          g->mode == PG_PING ? g->ttl : g->hop) != 0) {
            if (g->mode == PG_PING) {
                say(ch, 0, "PING: transmit failed. General failure.\n");
                g->sent++;
                g->next_at = g->sent_at + 1024;
            } else {
                g->us[g->probe] = -1, g->from[g->probe] = 0, g->probe++;
                g->next_at = g->sent_at;
            }
        } else {
            g->waiting = 1;
            if (g->mode == PG_PING)
                g->sent++;
        }
    }
    stream_at(g->waiting ? now + 8 : g->next_at);
    return 0;
}

/* ---- (DEFRAG, docs/v1/defrag.md D2) a drive of GLOS's own DOS defragmented: the engine on a thread of its own
   (fs/defragrun.c), shown here: at a terminal MS-DOS 6 DEFRAG's block map (the alternate screen, the map's cells
   drawn again as they change, a status line), elsewhere a line every tenth and a summary. Esc, Q or Ctrl+C stop
   it after the move under way, the volume whole. With neither /U nor /F, at a terminal: the map and the advice,
   and Enter starts the way advised (Esc leaves); elsewhere the advice alone. Exit code 0 done (or looked at), 1
   stopped, 2 refused. */
static struct shsess *ask_session_of(struct ssh_chan *ch, int esc_stops);

struct defragger {
    struct dfr *r;
    unsigned long seen_moves, seen_relooks;     /* (a run that makes no headway: said every 8 s) */
    u32 seen_at;
    char drv;
    int tty, cols, rows, map_w, map_h, drawn, last_tenth, asked;
    u32 t0;
    unsigned char *cells, *shown;
};

/* (the code page's blocks, as the shell's other output is: it makes them UTF-8 for the terminal; 437's, 850's, 852's
   and 866's alike) free, used, in pieces, staying, bad, being read, being written */
static const char *const df_glyph[7] = { "\xb0", "\xdb", "\xb2", "X", "B", "r", "W" };

static const char *df_s(unsigned long n)       /* a plural's s */
{
    return n == 1 ? "" : "s";
}

static void defragger_drop(void *arg)
{
    struct defragger *g = arg;
    dfr_let_go(g->r);
    kfree(g->cells);
    kfree(g->shown);
    kfree(g);
}

static const char *df_way(int way)
{
    return way == FDG_FULL ? "Full optimization" : way == FDG_FILES ? "Unfragment files only" : "Analysis";
}

/* At a terminal: the frame and legend once, then the map's cells that changed and the status line. */
static void df_draw(struct ssh_chan *ch, struct defragger *g)
{
    struct dfr *r = g->r;
    u32 room = 16384, n = (u32)(g->map_w * g->map_h), i;
    char *b = kmalloc(room), *p;
    int last = -2;
    if (!b)
        return;
    p = b;
    if (!g->drawn) {
        unsigned long kb = r->d.v->clusters * r->d.v->spc / 2;
        p += ksnprintf(p, 400, "\x1b[?1049h\x1b[?25l\x1b[0;37;40m\x1b[2J\x1b[1;1H GLOS DEFRAG  %c:  %s   %lu %s,"
                       " %u KB clusters\x1b[%d;2H%s used  %s in pieces  %s free  X stays  B bad  r reading  W writing",
                       g->drv, df_way(r->way), kb >= 10240 ? kb / 1024 : kb, kb >= 10240 ? "MB" : "KB",
                       r->d.v->spc / 2, g->rows - 1, df_glyph[1], df_glyph[2], df_glyph[0]);
        memset(g->shown, 0xFF, n);
        g->drawn = 1;
    }
    if (dfr_map(r, g->cells, n))
        for (i = 0; i < n && (u32)(p - b) < room - 120; i++) {
            if (g->cells[i] == g->shown[i])
                continue;
            if ((int)i != last + 1 || !(i % (u32)g->map_w))
                p += ksnprintf(p, 24, "\x1b[%u;%uH", 3 + i / (u32)g->map_w, 2 + i % (u32)g->map_w);
            p += ksnprintf(p, 8, "%s", df_glyph[g->cells[i] < 7 ? g->cells[i] : 0]);
            g->shown[i] = g->cells[i];
            last = (int)i;
        }
    if (r->way == FDG_LOOK) {                   /* (looked: the advice, and the keys) */
        int a = r->advice;
        p += ksnprintf(p, 120, "\x1b[%d;1H\x1b[K %lu of %lu files in pieces: %s", g->rows, r->d.in_pieces, r->d.files,
                       a == FDG_FULL ? "Full recommended.  Enter starts it, Esc leaves"
                       : a == FDG_FILES ? "Unfragment files only recommended.  Enter starts it, Esc leaves"
                       : "no need to defragment it.  Esc leaves");
    } else {
        u32 sec = (timer_ticks() - g->t0) / 1024;
        p += ksnprintf(p, 120, "\x1b[%d;1H\x1b[K %3u%%  %lu move%s, %lu KB moved  %u:%02u   Esc stops", g->rows,
                       fdg_permille(&r->d) / 10, r->d.moves, df_s(r->d.moves), r->d.moved_clusters * r->d.v->spc / 2,
                       sec / 60, sec % 60);
    }
    ssh_chan_write(ch, 0, (const uint8_t *)b, (uint32_t)(p - b));
    kfree(b);
}

static void df_summary(struct ssh_chan *ch, struct defragger *g)
{
    struct dfr *r = g->r;
    char b[420];
    if (g->drawn)
        say(ch, 0, "\x1b[?25h\x1b[?1049l");
    if (r->state == DFR_REFUSED || r->state == DFR_FAILED) {
        ksnprintf(b, sizeof b, "DEFRAG %c: %s\n", g->drv, r->why);
        say(ch, 1, b);
        return;
    }
    if (r->way == FDG_LOOK) {
        int a = r->advice;
        char how[40];
        if (a == FDG_LOOK)
            ksnprintf(how, sizeof how, "no need to defragment it");
        else
            ksnprintf(how, sizeof how, "DEFRAG %c: %s recommended", g->drv, a == FDG_FULL ? "/F" : "/U");
        ksnprintf(b, sizeof b, "DEFRAG %c: %lu of %lu files in pieces; the free space in %lu run%s: %s\n", g->drv,
                  r->d.in_pieces, r->d.files, r->d.free_runs, df_s(r->d.free_runs), how);
    } else {
        unsigned long was = r->d.in_pieces_before;
        ksnprintf(b, sizeof b, "DEFRAG %c: %s: %lu file%s %s in pieces, %lu %s; the free space in %lu run%s; %lu move%s"
                  " (%lu KB) in %u s\n", g->drv, r->stopped ? "stopped" : "done", was, df_s(was), was == 1 ? "was" : "were",
                  r->d.in_pieces, r->d.in_pieces == 1 ? "is" : "are", r->d.free_runs, df_s(r->d.free_runs), r->d.moves,
                  df_s(r->d.moves), r->d.moved_clusters * r->d.v->spc / 2, (timer_ticks() - g->t0) / 1024);
        if (r->d.open_left || r->d.relooks) {   /* (D3: open files left be; the drive changed under it) */
            char *e = b + strlen(b) - 1;        /* (before the line's end) */
            if (r->d.open_left)
                e += ksnprintf(e, sizeof b - (u32)(e - b), "; %lu open file%s left as %s", r->d.open_left,
                               df_s(r->d.open_left), r->d.open_left == 1 ? "it was" : "they were");
            if (r->d.relooks)
                e += ksnprintf(e, sizeof b - (u32)(e - b), "; looked at again %lu time%s (the drive changed)",
                               r->d.relooks, df_s(r->d.relooks));
            ksnprintf(e, sizeof b - (u32)(e - b), "\n");
        }
    }
    say(ch, 0, b);
}

static int defrag_turn(struct ssh_chan *ch, void *arg)
{
    struct defragger *g = arg;
    struct dfr *r = g->r;
    u32 now = timer_ticks();
    if (stream_broken(ch))
        r->stop = 1;
    if (r->state == DFR_RUNNING && (r->d.moves != g->seen_moves || r->d.relooks != g->seen_relooks || !g->seen_at)) {
        g->seen_moves = r->d.moves, g->seen_relooks = r->d.relooks, g->seen_at = now;
    } else if (r->state == DFR_RUNNING && now - g->seen_at > 8192) {
        kprintf("GLOS-DEFRAG %c: no headway where=%s thread=%u moves=%lu phase=%d item=%lu cur=%lu cursor=%lu at=%lu "
                "vm=%u lockw=%u\n", g->drv, r->where ? r->where : "?", r->thread ? r->thread->state : 9u,
                r->d.moves, r->d.phase, r->d.item, r->d.cur, r->d.cursor, r->d.at, vm.thread ? vm.thread->state : 9u,
                vm.lock_wait);
        g->seen_at = now;
    }
    if (ssh_chan_pending(ch) > ROOM / 2 || r->state == DFR_STARTING) {
        stream_at(now + 64);
        return 0;
    }
    if (g->tty && r->way == FDG_LOOK && r->state == DFR_DONE && r->finished && !stream_broken(ch)) {
        if (!g->asked) {                        /* (looked, at a terminal: the map, the advice; a key) */
            df_draw(ch, g);
            g->asked = 1;
        }
        if (stream_went(ch) && r->advice != FDG_LOOK) {
            char why[120];
            struct dfr *n = dfr_start(g->drv - 'A', r->advice, r->hidden, why, sizeof why);
            if (n) {                            /* (the run: its own header, its map from the start) */
                dfr_free(r);
                g->r = n, g->drawn = 0, g->t0 = now;
            }
        }
        stream_at(now + 128);
        return 0;
    }
    if (r->state == DFR_RUNNING || (r->state == DFR_DONE && r->way != FDG_LOOK)) {
        if (g->tty)
            df_draw(ch, g);
        else if ((int)(fdg_permille(&r->d) / 100) > g->last_tenth && r->state == DFR_RUNNING) {
            char b[80];
            g->last_tenth = (int)(fdg_permille(&r->d) / 100);
            ksnprintf(b, sizeof b, "DEFRAG %c: %d%%, %lu move%s\n", g->drv, g->last_tenth * 10, r->d.moves,
                      df_s(r->d.moves));
            say(ch, 0, b);
        }
    }
    if ((r->state == DFR_DONE || r->state == DFR_REFUSED || r->state == DFR_FAILED) && r->finished) {
        df_summary(ch, g);
        ssh_chan_exit(ch, r->state != DFR_DONE ? 2 : r->stopped ? 1 : 0);
        return 1;
    }
    stream_at(now + 256);
    return 0;
}

/* DEFRAG d: [/F | /U] [/H] [/Q]: /F Full, /U Files only, neither: looked at and advised; /H hidden files moved too;
   /Q the plain lines even at a terminal. */
static void defrag_cmd(struct ssh_chan *ch, const char *a)
{
    struct defragger *g;
    struct shsess *s;
    char why[120], word[16];
    int drive = -1, way = FDG_LOOK, hidden = 0, quiet = 0;
    u32 cols = 80, rows = 25, n;
    while (*a) {
        u32 k = 0;
        while (*a == ' ')
            a++;
        while (*a && *a != ' ' && k < sizeof word - 1)
            word[k++] = *a++;
        word[k] = 0;
        if (!k)
            break;
        if (k == 2 && word[1] == ':' && ((word[0] | 32) >= 'a' && (word[0] | 32) <= 'z'))
            drive = (word[0] | 32) - 'a';
        else if (!strcmp(word, "/F") || !strcmp(word, "/f"))
            way = FDG_FULL;
        else if (!strcmp(word, "/U") || !strcmp(word, "/u"))
            way = FDG_FILES;
        else if (!strcmp(word, "/H") || !strcmp(word, "/h"))
            hidden = 1;
        else if (!strcmp(word, "/Q") || !strcmp(word, "/q"))
            quiet = 1;
        else if (!strcmp(word, "/?")) {
            say(ch, 0, "Moves the parts of files together on a disk, so that each is one run.\n\n"
                       "DEFRAG d: [/F | /U] [/H] [/Q]\n\n"
                       "  d:  The drive (a fixed disk of GLOS's own DOS).\n"
                       "  /F  Full optimization: files one after another, the free space after them.\n"
                       "  /U  Unfragment files only: each file one run, the free space as it falls.\n"
                       "  /H  Moves hidden files too (system files always stay).\n"
                       "  /Q  Progress as plain lines, even at a terminal.\n\n"
                       "With neither /F nor /U the drive is looked at, and the way it needs said.\n"
                       "Esc, Q or Ctrl+C stop it after the move under way.\n");
            ssh_chan_exit(ch, 0);
            return;
        } else {
            ksnprintf(why, sizeof why, "Invalid switch - %s\n", word);
            say(ch, 1, why);
            ssh_chan_exit(ch, 2);
            return;
        }
    }
    if (drive < 0) {
        say(ch, 1, "DEFRAG d: [/F | /U] [/H] [/Q]  (DEFRAG /? says more)\n");
        ssh_chan_exit(ch, 2);
        return;
    }
    if ((s = ask_session_of(ch, 1)) != 0 && shsess_tty(s) && !quiet)
        shsess_size(s, &cols, &rows);
    if (!(g = kmalloc(sizeof *g))) {
        say(ch, 1, "no memory\n");
        ssh_chan_exit(ch, 2);
        return;
    }
    memset(g, 0, sizeof *g);
    g->drv = (char)('A' + drive);
    g->tty = s && shsess_tty(s) && !quiet && cols >= 40 && rows >= 12;
    g->cols = (int)cols, g->rows = (int)rows;
    g->map_w = (int)cols - 2, g->map_h = (int)rows - 4;
    g->last_tenth = -1;
    g->t0 = timer_ticks();
    n = (u32)(g->map_w * g->map_h);
    if (g->tty && (!(g->cells = kmalloc(n)) || !(g->shown = kmalloc(n))))
        g->tty = 0;
    if (!(g->r = dfr_start(drive, way, hidden, why, sizeof why))) {
        say(ch, 1, "DEFRAG: ");
        say(ch, 1, why);
        say(ch, 1, "\n");
        ssh_chan_exit(ch, 2);
        defragger_drop(g);
        return;
    }
    if (stream_add(ch, defrag_turn, defragger_drop, g) != 0) {
        say(ch, 1, "DEFRAG: busy\n");
        ssh_chan_exit(ch, 2);
        defragger_drop(g);
        return;
    }
    stream_at(timer_ticks());
}

/* PING target [-n N | -c N] [-l size | -s size] [-w ms | -W s] [-t] [-i TTL] [-4]; TRACERT [-d] [-h hops] [-w ms]
   target; traceroute [-I] [-n] [-m hops] [-w s] [-q 3] target */
static void ping_cmd(struct ssh_chan *ch, int mode, const char *a)
{
    static const char *const usage[] = {
        "PING target [-n count] [-l size] [-w ms] [-t] [-i TTL]  (and -c count, -s size, -W seconds)\n",
        "TRACERT [-d] [-h maximum_hops] [-w ms] target\n",
        "traceroute [-I] [-n] [-m max_ttl] [-w seconds] [-q 3] host\n" };
    struct pinger *g = kmalloc(sizeof *g);
    const char *w = a;
    char word[64];
    int bad = 0;
    if (!g) {
        say(ch, 1, "no memory\n");
        ssh_chan_exit(ch, 1);
        return;
    }
    memset(g, 0, sizeof *g);
    g->look = -1;
    g->mode = (u8)mode;
    g->count = 4, g->size = 32, g->hops = 30, g->ttl = 128;
    g->timeout = mode == PG_TRACEROUTE ? 5 * 1024 : 4 * 1024;
    while (*w && !bad) {
        u32 i, v = 0;
        int has_v = 0;
        while (*w == ' ')
            w++;
        for (i = 0; w[i] && w[i] != ' ' && i < sizeof word - 1; i++)
            word[i] = w[i];
        word[i] = 0;
        w += i;
        if (!word[0])
            break;
        if ((word[0] == '-' || (word[0] == '/' && mode != PG_TRACEROUTE)) && word[1] && !word[2]) {
            char f = word[1], flag = (char)(f >= 'A' && f <= 'Z' && mode != PG_TRACEROUTE ? f + 32 : f);
            int needs = (mode == PG_PING && (flag == 'n' || flag == 'c' || flag == 'l' || flag == 's' || flag == 'w'
                                             || flag == 'W' || flag == 'i'))
                        || (mode == PG_TRACERT && (flag == 'h' || flag == 'w'))
                        || (mode == PG_TRACEROUTE && (flag == 'm' || flag == 'w' || flag == 'q'));
            if (needs) {
                while (*w == ' ')
                    w++;
                for (; *w >= '0' && *w <= '9'; w++)
                    v = v * 10 + (u32)(*w - '0'), has_v = 1;
                if (!has_v || (*w && *w != ' ')) {
                    bad = 1;
                    break;
                }
            }
            if (mode == PG_PING && (flag == 'n' || flag == 'c'))
                g->count = v ? v : 1;
            else if (mode == PG_PING && (flag == 'l' || flag == 's'))
                g->size = v > 1472 ? 1472 : v;
            else if (mode == PG_PING && flag == 'w')
                g->timeout = v * 1024 / 1000 + 1;
            else if (mode == PG_PING && flag == 'W')
                g->timeout = v * 1024;
            else if (mode == PG_PING && flag == 't')
                g->forever = 1;
            else if (mode == PG_PING && flag == 'i')
                g->ttl = (u8)(v > 255 ? 255 : v ? v : 1);
            else if (mode == PG_TRACERT && flag == 'h')
                g->hops = (u8)(v ? (v > 255 ? 255 : v) : 30);
            else if (mode == PG_TRACERT && flag == 'w')
                g->timeout = v * 1024 / 1000 + 1;
            else if (mode == PG_TRACEROUTE && flag == 'm')
                g->hops = (u8)(v ? (v > 255 ? 255 : v) : 30);
            else if (mode == PG_TRACEROUTE && flag == 'w')
                g->timeout = v * 1024;
            else if (!((mode == PG_PING && flag == '4') || (mode == PG_TRACERT && flag == 'd')
                       || (mode == PG_TRACEROUTE && (flag == 'I' || flag == 'n' || flag == 'q'))))
                bad = 1;
        } else if (!g->name[0]) {
            ksnprintf(g->name, sizeof g->name, "%s", word);
        } else {
            bad = 1;
        }
    }
    if (bad || !g->name[0]) {
        say(ch, 1, usage[mode]);
        ssh_chan_exit(ch, 1);
        kfree(g);
        return;
    }
    if (!(g->p = net_ping_open())) {
        say(ch, 1, "no network card, or no room for the echoes\n");
        ssh_chan_exit(ch, 1);
        kfree(g);
        return;
    }
    {
        unsigned long ip;
        if (cfg_ip4(g->name, &ip) && !*cfg_ip4(g->name, &ip))
            g->ip = (u32)ip;
        else if ((g->look = net_lookup_start(g->name)) < 0) {
            say(ch, 1, "the name can't be looked up now\n");
            ssh_chan_exit(ch, 1);
            pinger_drop(g);
            return;
        }
    }
    g->hop = 1;
    if (stream_add(ch, ping_turn, pinger_drop, g) != 0) {
        say(ch, 1, "busy: too many commands under way\n");
        ssh_chan_exit(ch, 1);
        pinger_drop(g);
        return;
    }
    stream_at(timer_ticks());
}

/* ---- (C3c, docs/v1/cli.md) the tables: ARP -a / -g / -d and ip neigh (lwIP's ARP cache); NETSTAT [-a] [-n] and
   ss [-t] [-u] [-l] [-n] [-a] (lwIP's TCP and UDP PCBs: GLOS's and the apps'). Copied on the net thread
   (nettab.c), put in words by tabfmt.c. */

#define TAB_OUT 8192u

static void tab_out(struct ssh_chan *ch, int which, int a, int b, int c, int d)
{
    char *out = kmalloc(TAB_OUT);
    struct tf_arp *e = 0;
    struct tf_conn *k = 0;
    int n, len = 0;
    struct ipc_view v;
    if (!out || (which <= 1 ? !(e = kmalloc(64 * sizeof *e)) : !(k = kmalloc(96 * sizeof *k)))) {
        say(ch, 1, "no memory\n");
        ssh_chan_exit(ch, 1);
        goto done;
    }
    n = which <= 1 ? net_arp(e, 64) : net_conns(k, 96);
    if (n < 0) {
        say(ch, 1, "no network card\n");
        ssh_chan_exit(ch, 1);
        goto done;
    }
    if (which == 0)
        len = tf_arp_a(out, TAB_OUT, net_view(&v) == 0 ? v.ip : 0, e, n);
    else if (which == 1)
        len = tf_ip_neigh(out, TAB_OUT, e, n);
    else if (which == 2)
        len = tf_netstat(out, TAB_OUT, k, n, a);
    else
        len = tf_ss(out, TAB_OUT, k, n, a, b, c, d);
    ssh_chan_write(ch, 0, (const uint8_t *)out, (uint32_t)len);
    ssh_chan_exit(ch, 0);
done:
    if (out)
        kfree(out);
    if (e)
        kfree(e);
    if (k)
        kfree(k);
}

/* ARP -a | -g | -d [address | *]  (-s, a static entry: not kept by GLOS) */
static void arp_cmd(struct ssh_chan *ch, const char *a)
{
    while (*a == ' ')
        a++;
    if (!*a || arg_is(a, "a") || arg_is(a, "g")) {
        tab_out(ch, 0, 0, 0, 0, 0);
    } else if (arg_is(a, "d")) {
        if (net_arp_clear() != 0) {
            say(ch, 1, "no network card\n");
            ssh_chan_exit(ch, 1);
            return;
        }
        ssh_chan_exit(ch, 0);                   /* (one address or all: the cache is emptied, its entries come
                                                   back as they are needed) */
    } else if (arg_is(a, "s")) {
        say(ch, 1, "ARP -s: GLOS keeps no static entries\n");
        ssh_chan_exit(ch, 1);
    } else {
        say(ch, 1, "ARP -a | -g | -d [address]\n");
        ssh_chan_exit(ch, 1);
    }
}

/* NETSTAT [-a] [-n] [-o] | -r (ROUTE PRINT's) */
static void netstat_cmd(struct ssh_chan *ch, const char *a)
{
    int all = 0, routes = 0;
    while (*a) {
        while (*a == ' ')
            a++;
        if (!*a)
            break;
        if ((*a == '-' || *a == '/') && a[1]) {
            const char *f;
            for (f = a + 1; *f && *f != ' '; f++) {
                char c = (char)(*f >= 'A' && *f <= 'Z' ? *f + 32 : *f);
                if (c == 'a')
                    all = 1;
                else if (c == 'r')
                    routes = 1;
                else if (c != 'n' && c != 'o') {
                    say(ch, 1, "NETSTAT [-a] [-n] | -r\n");
                    ssh_chan_exit(ch, 1);
                    return;
                }
            }
        } else {
            say(ch, 1, "NETSTAT [-a] [-n] | -r\n");
            ssh_chan_exit(ch, 1);
            return;
        }
        a = next_word(a);
    }
    if (routes)
        route_out(ch, 0);
    else
        tab_out(ch, 2, all, 0, 0, 0);
}

/* ss [-t] [-u] [-l] [-a] [-n] [-p]: Linux's (letters run together, -tuln) */
static void ss_cmd(struct ssh_chan *ch, const char *a)
{
    int tcp = 0, udp = 0, listening = 0, all = 0;
    while (*a) {
        while (*a == ' ')
            a++;
        if (!*a)
            break;
        if (*a == '-' && a[1]) {
            const char *f;
            for (f = a + 1; *f && *f != ' '; f++)
                if (*f == 't')
                    tcp = 1;
                else if (*f == 'u')
                    udp = 1;
                else if (*f == 'l')
                    listening = 1;
                else if (*f == 'a')
                    all = 1;
                else if (*f != 'n' && *f != 'p' && *f != 'e' && *f != '4') {
                    say(ch, 1, "ss [-t] [-u] [-l] [-a] [-n]\n");
                    ssh_chan_exit(ch, 1);
                    return;
                }
        }
        a = next_word(a);
    }
    if (!tcp && !udp)
        tcp = udp = 1;
    tab_out(ch, 3, tcp, udp, listening, all);
}

/* ---- (C3c, docs/v1/cli.md) NSLOOKUP name [server] (Windows'), host [-t A] name [server] and dig [@server] name [A]
   [+short] (Linux's): a query of GLOS's own (dnsq.c; dnsfmt.c makes it and reads the answer) to the server named,
   else the first one set, and the answer's addresses and aliases as each command prints them. Two tries of 2 s
   each. A name only: an address's name (a PTR record) is not asked yet. A port other than 53: NSLOOKUP's
   -port=N, host's and dig's -p N (Loop A's own server answers on one). */

enum { DQ_NSLOOKUP, DQ_HOST, DQ_DIG };

#define DQ_RR 16

struct dnsq {
    struct net_dns *d;
    u8 mode, brief, tries;
    u16 id, port;
    u32 server, sent_at;
    int qn;
    char name[128];
    u8 q[300], r[512];
};

static void dnsq_drop(void *arg)
{
    struct dnsq *k = arg;
    net_dns_close(k->d);
    kfree(k);
}

/* The answer's words (rcode -1: none in time), and the command's exit: NSLOOKUP's and host's 0 with an address
   found, else 1; dig's 0 with any answer, 9 with none (as dig's) */
static int dnsq_end(struct ssh_chan *ch, struct dnsq *k, const struct dns_rr *rr, int n, int rcode)
{
    char *b = kmalloc(4096);
    int len, i, found = 0;
    for (i = 0; i < n; i++)
        found |= rr[i].type == DNS_A;
    if (!b) {
        say(ch, 1, "no memory\n");
        ssh_chan_exit(ch, 1);
        return 1;
    }
    len = k->mode == DQ_NSLOOKUP ? dns_nslookup(b, 4096, k->server, k->name, rr, n, rcode)
        : k->mode == DQ_HOST ? dns_host(b, 4096, k->name, rr, n, rcode)
        : dns_dig(b, 4096, k->server, k->port, k->name, rr, n, rcode, k->brief);
    ssh_chan_write(ch, 0, (const uint8_t *)b, (uint32_t)len);
    kfree(b);
    ssh_chan_exit(ch, k->mode == DQ_DIG ? (rcode < 0 ? 9 : 0) : (rcode == 0 && found ? 0 : 1));
    return 1;
}

static int dnsq_turn(struct ssh_chan *ch, void *arg)
{
    struct dnsq *k = arg;
    u32 now = timer_ticks();
    int n;
    if (stream_broken(ch)) {
        ssh_chan_exit(ch, 1);
        return 1;
    }
    while ((n = net_dns_take(k->d, k->r, sizeof k->r)) > 0) {
        struct dns_rr *rr = kmalloc(DQ_RR * sizeof *rr);
        int rcode = 0, got;
        if (!rr) {
            say(ch, 1, "no memory\n");
            ssh_chan_exit(ch, 1);
            return 1;
        }
        if ((got = dns_answer(k->r, n, k->id, rr, DQ_RR, &rcode)) >= 0) {
            dnsq_end(ch, k, rr, got, rcode);
            kfree(rr);
            return 1;
        }
        kfree(rr);                              /* (not an answer to this query: another awaited) */
    }
    if (!k->tries || now - k->sent_at >= 2048) {
        if (k->tries == 2)
            return dnsq_end(ch, k, 0, 0, -1);
        k->tries++;
        k->sent_at = now;
        if (net_dns_send(k->d, k->server, k->port, k->q, k->qn) != 0) {
            say(ch, 1, "the query could not be sent\n");
            ssh_chan_exit(ch, 1);
            return 1;
        }
    }
    stream_at(now + 8);
    return 0;
}

static int dq_port(const char *w, u16 *port)    /* a port's number: 1, or 0 not one */
{
    u32 v = 0;
    if (!*w)
        return 0;
    for (; *w >= '0' && *w <= '9'; w++)
        if ((v = v * 10 + (u32)(*w - '0')) > 65535)
            return 0;
    *port = (u16)v;
    return !*w && v;
}

static void dnsq_cmd(struct ssh_chan *ch, int mode, const char *a)
{
    static const char *const usage[] = {
        "NSLOOKUP [-type=A] [-port=N] name [server]  (GLOS's asks one name: no interactive mode)\n",
        "host [-t A] [-p port] name [server]\n",
        "dig [@server] [-p port] name [A] [+short]\n" };
    struct dnsq *k = kmalloc(sizeof *k);
    char word[128], server[40] = "";
    int bad = 0;
    if (!k) {
        say(ch, 1, "no memory\n");
        ssh_chan_exit(ch, 1);
        return;
    }
    memset(k, 0, sizeof *k);
    k->mode = (u8)mode;
    while (*a && !bad) {
        u32 i;
        while (*a == ' ')
            a++;
        for (i = 0; a[i] && a[i] != ' ' && i < sizeof word - 1; i++)
            word[i] = a[i];
        word[i] = 0;
        a = next_word(a);
        if (!word[0])
            break;
        if (mode == DQ_NSLOOKUP && word[0] == '-') {
            const char *v = word + 1;
            while (*v && *v != '=')
                v++;
            if (!strncmp(word, "-port=", 6))
                bad = !dq_port(word + 6, &k->port);
            else
                bad = !(*v && (arg_is(v + 1, "a") && (!strncmp(word, "-type=", 6) || !strncmp(word, "-q=", 3)
                                                      || !strncmp(word, "-querytype=", 11))));
        } else if ((mode == DQ_HOST || mode == DQ_DIG) && !strcmp(word, "-p")) {
            for (i = 0; a[i] && a[i] != ' ' && i < sizeof word - 1; i++)
                word[i] = a[i];
            word[i] = 0;
            a = next_word(a);
            bad = !dq_port(word, &k->port);
        } else if (mode == DQ_HOST && word[0] == '-') {
            if (!strcmp(word, "-t")) {
                for (i = 0; a[i] && a[i] != ' '; i++)
                    ;
                bad = !(i == 1 && (a[0] == 'A' || a[0] == 'a'));
                a = next_word(a);
            } else {
                bad = strcmp(word, "-4") != 0;
            }
        } else if (mode == DQ_DIG && word[0] == '@') {
            ksnprintf(server, sizeof server, "%s", word + 1);
        } else if (mode == DQ_DIG && word[0] == '+') {
            if (!strcmp(word, "+short"))
                k->brief = 1;
            else
                bad = 1;
        } else if (mode == DQ_DIG && k->name[0] && (arg_is(word, "a") || arg_is(word, "in"))) {
            ;                                   /* (dig name A, dig name IN A) */
        } else if (mode == DQ_DIG && word[0] == '-') {
            bad = strcmp(word, "-4") != 0;
        } else if (!k->name[0]) {
            ksnprintf(k->name, sizeof k->name, "%s", word);
        } else if (mode != DQ_DIG && !server[0]) {
            ksnprintf(server, sizeof server, "%s", word);
        } else {
            bad = 1;
        }
    }
    if (bad || !k->name[0]) {
        say(ch, 1, usage[mode]);
        ssh_chan_exit(ch, 2);
        kfree(k);
        return;
    }
    {
        unsigned long ip;
        struct ipc_view v;
        if (cfg_ip4(k->name, &ip) && !*cfg_ip4(k->name, &ip)) {
            say(ch, 1, "an address's name (a PTR record) isn't asked yet: a name only\n");
            ssh_chan_exit(ch, 1);
            kfree(k);
            return;
        }
        if (server[0]) {
            if (!(cfg_ip4(server, &ip) && !*cfg_ip4(server, &ip))) {
                say(ch, 1, "the server is an address (10.0.2.3, say)\n");
                ssh_chan_exit(ch, 1);
                kfree(k);
                return;
            }
            k->server = (u32)ip;
        } else if (net_view(&v) == 0 && v.dns[0]) {
            k->server = (u32)v.dns[0];
        } else {
            say(ch, 1, "no DNS server is set (IPCONFIG /ALL; CONFIG [net] dns)\n");
            ssh_chan_exit(ch, 1);
            kfree(k);
            return;
        }
    }
    randombytes(&k->id, sizeof k->id);
    if ((k->qn = dns_query(k->q, sizeof k->q, k->id, k->name, DNS_A)) < 0) {
        say(ch, 1, "not a name that can be asked\n");
        ssh_chan_exit(ch, 1);
        kfree(k);
        return;
    }
    if (!(k->d = net_dns_open())) {
        say(ch, 1, "no network card, or no room for the query\n");
        ssh_chan_exit(ch, 1);
        kfree(k);
        return;
    }
    if (stream_add(ch, dnsq_turn, dnsq_drop, k) != 0) {
        say(ch, 1, "busy: too many commands under way\n");
        ssh_chan_exit(ch, 1);
        dnsq_drop(k);
        return;
    }
    stream_at(timer_ticks());
}

/* ---- (C3c, docs/v1/cli.md) ROUTE PRINT / ADD / DELETE / CHANGE (Windows'), ip route [show | add | replace | del]
   (Linux's) and NETSTAT -r: the routes beyond the card's network (kernel/net/route.c: lwIP's gateway hook), put
   in words by routefmt.c. ROUTE ADD's route lasts until GLOS stops, -p saves it ([net] routes); ip route's are
   saved, as ip addr's are. The default gateway is [net] gateway: ip route add/del default sets it; ROUTE sends
   one to IPCONFIG /SET. */

static void route_out(struct ssh_chan *ch, int linux_words)
{
    struct rt_route r[RT_MAX];
    struct ipc_view v;
    char *b = kmalloc(4096);
    int n = net_routes(r, RT_MAX), len;
    if (!b) {
        say(ch, 1, "no memory\n");
        ssh_chan_exit(ch, 1);
        return;
    }
    if (n < 0 || net_view(&v) != 0) {
        say(ch, 1, "no network card\n");
        ssh_chan_exit(ch, 1);
    } else {
        len = linux_words ? rt_ip_route(b, 4096, &v, r, n) : rt_route_print(b, 4096, &v, r, n);
        ssh_chan_write(ch, 0, (const uint8_t *)b, (uint32_t)len);
        ssh_chan_exit(ch, 0);
    }
    kfree(b);
}

/* [net] routes written again: the saved routes, without drop's network, with one more (with). 0, or -1 (said). */
static int routes_save(struct ssh_chan *ch, const char *who, const struct rt_route *with, const struct rt_route *drop)
{
    struct rt_route r[RT_MAX + 1];
    char t[220];
    int n = net_routes(r, RT_MAX), i, k = 0;
    if (n < 0) {
        say(ch, 1, "no network card\n");
        ssh_chan_exit(ch, 1);
        return -1;
    }
    for (i = 0; i < n; i++)
        if (!(drop && r[i].dest == drop->dest && r[i].mask == drop->mask))
            r[k++] = r[i];
    if (with)
        r[k++] = *with;
    rt_text(t, sizeof t, r, k);
    if (net_set(ch, who, "routes", t) != 0)
        return -1;
    net_routes_load(1);
    return 0;
}

/* A new route's sense: its network whole under its mask, its router on the card's network. 0, or why. */
static const char *route_check(const struct rt_route *r)
{
    struct ipc_view v;
    if (r->dest & ~r->mask)
        return "The specified mask parameter is invalid. (Destination & Mask) != Destination.";
    if (!r->mask)
        return "the default route is the gateway: IPCONFIG /SET (or ip route add default via ROUTER)";
    if (net_view(&v) != 0 || !v.up || !v.ip)
        return "no address on the network yet";
    if ((r->gw & v.mask) != (v.ip & v.mask) || r->gw == v.ip)
        return "the gateway isn't a router on this network (IPCONFIG)";
    return 0;
}

static int word_ip(const char *a, unsigned long *ip)  /* an address, the whole word */
{
    const char *e = cfg_ip4(a, ip);
    return e && (!*e || *e == ' ');
}

/* ROUTE [-p] [-4] PRINT | ADD dest [MASK mask] gateway [METRIC n] [IF n] | DELETE dest [MASK mask] [gateway] |
   CHANGE dest [MASK mask] gateway [METRIC n] */
static void route_cmd(struct ssh_chan *ch, const char *a)
{
    static const char usage[] = "ROUTE [-p] PRINT | ADD dest [MASK mask] gateway [METRIC n] | DELETE dest [MASK mask] | "
                                "CHANGE dest [MASK mask] gateway [METRIC n]\n";
    struct rt_route r;
    int persist = 0, cmd = 0, i, has_mask = 0, has_gw = 0, e;
    char b[200];
    const char *why;
    memset(&r, 0, sizeof r);
    r.metric = 1;
    r.mask = 0xFFFFFFFFul;                      /* (no MASK: a host's route, as Windows') */
    while (*a == ' ')
        a++;
    for (; *a == '-' || *a == '/'; a = next_word(a))
        if (arg_is(a, "p"))
            persist = 1;
        else if (!arg_is(a, "4")) {
            say(ch, 1, arg_is(a, "f") ? "ROUTE -f: GLOS keeps the card's own routes; ROUTE DELETE the others\n" : usage);
            ssh_chan_exit(ch, 1);
            return;
        }
    cmd = arg_is(a, "print") ? 1 : arg_is(a, "add") ? 2 : arg_is(a, "delete") ? 3 : arg_is(a, "change") ? 4 : 0;
    a = next_word(a);
    if (cmd == 1) {
        route_out(ch, 0);
        return;
    }
    if (!cmd || !word_ip(a, &r.dest)) {
        say(ch, 1, usage);
        ssh_chan_exit(ch, 1);
        return;
    }
    for (a = next_word(a); *a; a = next_word(a)) {
        unsigned long v;
        if (arg_is(a, "mask") && word_ip(next_word(a), &r.mask) && rt_mask_len(r.mask) >= 0) {
            has_mask = 1;
            a = next_word(a);
        } else if (arg_is(a, "metric") || arg_is(a, "if")) {
            const char *p = next_word(a);
            for (v = 0, i = 0; *p >= '0' && *p <= '9' && i < 4; p++, i++)
                v = v * 10 + (unsigned long)(*p - '0');
            if (!i || (*p && *p != ' ')) {
                say(ch, 1, usage);
                ssh_chan_exit(ch, 1);
                return;
            }
            if (arg_is(a, "metric"))
                r.metric = v ? (unsigned)v : 1;
            a = next_word(a);
        } else if (!has_gw && word_ip(a, &r.gw)) {
            has_gw = 1;
        } else if ((*a == '-' || *a == '/') && arg_is(a, "p")) {
            persist = 1;                        /* (-p after the route too) */
        } else {
            say(ch, 1, arg_is(a, "mask") ? "ROUTE: the mask is ones from the left (255.255.255.0)\n" : usage);
            ssh_chan_exit(ch, 1);
            return;
        }
    }
    if (cmd == 3) {                             /* DELETE: every route to dest (its MASK too, said) */
        e = net_route_del(r.dest, r.mask, has_mask);
        if (e < 0) {
            say(ch, 1, "no network card\n");
            ssh_chan_exit(ch, 1);
        } else if (!e) {
            say(ch, 1, "The route deletion failed: Element not found.\n\n");
            ssh_chan_exit(ch, 1);
        } else if (!(e & 2) || routes_save(ch, "ROUTE", 0, 0) == 0) {
            say(ch, 0, " OK!\n");
            ssh_chan_exit(ch, 0);
        }
        return;
    }
    if (!has_gw) {
        say(ch, 1, usage);
        ssh_chan_exit(ch, 1);
        return;
    }
    if ((why = route_check(&r)) != 0) {
        ksnprintf(b, sizeof b, "The route %s failed: %s\n\n", cmd == 2 ? "addition" : "change", why);
        say(ch, 1, b);
        ssh_chan_exit(ch, 1);
        return;
    }
    if (cmd == 4) {                             /* CHANGE: the route there given a new router, saved as it was */
        struct rt_route all[RT_MAX];
        int n = net_routes(all, RT_MAX), at = -1;
        for (i = 0; i < n; i++)
            if (all[i].dest == r.dest && all[i].mask == r.mask)
                at = i;
        if (at < 0) {
            say(ch, 1, "The route change failed: Element not found.\n\n");
            ssh_chan_exit(ch, 1);
            return;
        }
        r.saved = all[at].saved;
        net_route_del(r.dest, r.mask, 1);
        if (r.saved) {
            if (routes_save(ch, "ROUTE", &r, 0) != 0)
                return;
        } else if (net_route_add(&r) != 0) {
            say(ch, 1, "no network card\n");
            ssh_chan_exit(ch, 1);
            return;
        }
        say(ch, 0, " OK!\n");
        ssh_chan_exit(ch, 0);
        return;
    }
    if (persist) {
        struct rt_route all[RT_MAX];
        int n = net_routes(all, RT_MAX);
        for (i = 0; i < n; i++)
            if (all[i].dest == r.dest && all[i].mask == r.mask) {
                say(ch, 1, "The route addition failed: The object already exists.\n\n");
                ssh_chan_exit(ch, 1);
                return;
            }
        r.saved = 1;
        if (routes_save(ch, "ROUTE", &r, 0) != 0)
            return;
    } else if ((e = net_route_add(&r)) != 0) {
        say(ch, 1, e == -2 ? "The route addition failed: The object already exists.\n\n"
                   : e == -3 ? "The route addition failed: GLOS keeps 8 routes at most.\n\n" : "no network card\n");
        ssh_chan_exit(ch, 1);
        return;
    }
    say(ch, 0, " OK!\n");
    ssh_chan_exit(ch, 0);
}

/* ip route [show | list] | add|replace NET/NN via ROUTER [metric N] [dev eth0] | del NET/NN [via ROUTER];
   NET default: [net] gateway's */
static void ip_route_cmd(struct ssh_chan *ch, const char *a)
{
    static const char usage[] = "ip route [show | add NET/NN via ROUTER [metric N] | replace ... | del NET/NN]  (NET "
                                "default: the gateway)\n";
    struct rt_route r;
    char net[24], gw[20] = "";
    int add, replace, i, len = 32, is_default;
    unsigned long v;
    if (!*a || arg_is(a, "show") || arg_is(a, "list") || arg_is(a, "ls")) {
        route_out(ch, 1);
        return;
    }
    add = arg_is(a, "add");
    replace = arg_is(a, "replace") || arg_is(a, "change");
    if (!add && !replace && !arg_is(a, "del") && !arg_is(a, "delete")) {
        say(ch, 1, usage);
        ssh_chan_exit(ch, 1);
        return;
    }
    a = next_word(a);
    for (i = 0; a[i] && a[i] != ' ' && i < (int)sizeof net - 1; i++)
        net[i] = a[i];
    net[i] = 0;
    memset(&r, 0, sizeof r);
    r.metric = 1, r.saved = 1;
    is_default = !strcmp(net, "default") || !strcmp(net, "0.0.0.0/0");
    if (!is_default) {
        const char *e = cfg_ip4(net, &r.dest);
        if (e && *e == '/') {
            for (e++, len = 0, i = 0; *e >= '0' && *e <= '9' && i < 2; e++, i++)
                len = len * 10 + (*e - '0');
            if (!i || len > 32)
                e = 0;
        }
        if (!e || *e) {
            say(ch, 1, usage);
            ssh_chan_exit(ch, 1);
            return;
        }
        r.mask = rt_len_mask(len);
    }
    for (a = next_word(a); *a; a = next_word(a)) {
        if (arg_is(a, "via") && word_ip(next_word(a), &r.gw)) {
            a = next_word(a);
            for (i = 0; a[i] && a[i] != ' ' && i < (int)sizeof gw - 1; i++)
                gw[i] = a[i];
            gw[i] = 0;
        } else if (arg_is(a, "metric") && (a = next_word(a), *a >= '0' && *a <= '9')) {
            for (v = 0; *a >= '0' && *a <= '9'; a++)
                v = v * 10 + (unsigned long)(*a - '0');
            r.metric = v ? (unsigned)v : 1;
        } else if (arg_is(a, "dev") && arg_is(next_word(a), "eth0")) {
            a = next_word(a);
        } else if (!(arg_is(a, "proto") || arg_is(a, "scope")) || !*(a = next_word(a))) {
            say(ch, 1, usage);
            ssh_chan_exit(ch, 1);
            return;
        }
    }
    if (is_default) {                           /* the gateway: C3a's setting */
        if ((add || replace) && !gw[0]) {
            say(ch, 1, usage);
            ssh_chan_exit(ch, 1);
        } else if (!net_set(ch, "ip", "gateway", add || replace ? gw : "")) {
            ssh_chan_exit(ch, 0);
        }
        return;
    }
    if (!add && !replace) {
        struct rt_route all[RT_MAX];
        int n = net_routes(all, RT_MAX), found = -1;
        for (i = 0; i < n; i++)
            if (all[i].dest == r.dest && all[i].mask == r.mask)
                found = i;
        if (found < 0) {
            say(ch, 1, "RTNETLINK answers: No such process\n");
            ssh_chan_exit(ch, 2);
            return;
        }
        net_route_del(r.dest, r.mask, 1);
        if (!all[found].saved || routes_save(ch, "ip", 0, 0) == 0)
            ssh_chan_exit(ch, 0);
        return;
    }
    if (!gw[0]) {
        say(ch, 1, usage);
        ssh_chan_exit(ch, 1);
        return;
    }
    if (route_check(&r) != 0) {
        say(ch, 1, r.dest & ~r.mask ? "Error: Invalid prefix for given prefix length.\n"
                                    : "Error: Nexthop has invalid gateway.\n");
        ssh_chan_exit(ch, 2);
        return;
    }
    {
        struct rt_route all[RT_MAX];
        int n = net_routes(all, RT_MAX), there = 0;
        for (i = 0; i < n; i++)
            there |= all[i].dest == r.dest && all[i].mask == r.mask;
        if (there && !replace) {
            say(ch, 1, "RTNETLINK answers: File exists\n");
            ssh_chan_exit(ch, 2);
            return;
        }
        if (there)
            net_route_del(r.dest, r.mask, 1);   /* (replace: the old one's place taken) */
        if (routes_save(ch, "ip", &r, &r) == 0)
            ssh_chan_exit(ch, 0);
    }
}

/* ---- (C3d, docs/v1/cli.md) nc, Linux's netcat with OpenBSD's flags and words: nc [-v] [-u] [-z] [-w s] host
   port, and nc -l [-p] port. A connection of the kernel's own (sock.c's: sock_kernel) whose bytes are the
   command's: what comes in on the channel (the SSH client's input, or GLOS's shell's) goes out, what comes back is
   its output. The input's end ends this side (a FIN once all has gone, as nc -N), the other end's close ends nc.
   -l takes one connection, or with -u the first datagram's sender, and answers there. -w: a connection not made,
   or idle, for that long ends it (not -l's wait). -z: the port tried, nothing sent. Ctrl+C ends it. */

#define NC_RING 0x40000u                        /* (the SSH channel's window: what a client may send ahead) */

struct ncat {
    struct app *k;
    u32 id, lid;                                /* the connection or datagram port; the port listened on (0: none) */
    u8 udp, listen, zero, verbose, in_eof, shut, started, open, peer_set;
    int look;                                   /* a name being looked up, or -1 */
    char host[64];
    u32 ip, port;                               /* where to (-l: the port listened on) */
    u32 wait, last;                             /* -w in ticks (0: none); the tick anything last moved */
    u32 peer, peer_port;                        /* UDP: where its datagrams go (-l: the first sender) */
    u8 *ring;
    u32 in_at, in_n;                            /* the input waiting to go: at, how much */
    u32 owed;                                   /* ... of it, bytes `win`'s window is owed once they have gone */
    struct ssh_chan *ch;                        /* its own channel */
    struct ssh_chan *win;                       /* the SSH channel its input comes on, held (its window opens as the
                                                   input goes out): ch, or its shell's; 0 none */
    int ask;                                    /* run for a shell's session: asks[ask - 1]; 0 not */
    u8 cooked;                                  /* typed at a terminal: a line at a time, shown as typed */
    u8 esc, last_cr;
    u32 line_n;
    u8 line[256];
    u8 out[2048];
};

static void nc_borrow(struct ssh_chan *ch, struct ncat *c);     /* (with asks[], below) */
static void nc_give_back(struct ncat *c);

static void nc_drop(void *arg)
{
    struct ncat *c = arg;
    nc_give_back(c);
    if (c->id)
        sock_close(c->k, c->id, 0);
    if (c->lid)
        sock_close(c->k, c->lid, 0);
    kfree(c->ring);
    kfree(c);
}

/* Input kept to go out (an SSH channel's window keeps it within the ring); owed: it came on `win`. */
static void nc_input(struct ncat *c, const uint8_t *d, uint32_t n, int owed)
{
    while (n && c->in_n < NC_RING) {
        u32 at = (c->in_at + c->in_n) % NC_RING, k = NC_RING - at;
        if (k > n)
            k = n;
        if (k > NC_RING - c->in_n)
            k = NC_RING - c->in_n;
        memcpy(c->ring + at, d, k);
        c->in_n += k, d += k, n -= k;
        if (owed)
            c->owed += k;
    }
    if (n && owed && c->win)
        ssh_chan_consumed(c->win, n);           /* (more than the window: not kept) */
    stream_at(timer_ticks());
}

static void nc_echo(struct ncat *c, const char *t, u32 n)
{
    ssh_chan_write(c->ch, 1, (const uint8_t *)t, n);    /* (stderr: the terminal's, whatever > says) */
}

/* What came for it: typed at a terminal (typed, its session a terminal's: a line at a time, shown as it is typed,
   Enter its \n, Backspace, Ctrl+C its end, Ctrl+D or Ctrl+Z at a line's start its input's end), or bytes as they
   are (an SSH client's input, a < file). owed: it came on `win`. */
static void nc_feed(struct ncat *c, const uint8_t *d, uint32_t n, int typed, int owed)
{
    u32 i;
    if (!typed || !c->cooked) {
        nc_input(c, d, n, owed);
        return;
    }
    if (owed && c->win)
        ssh_chan_consumed(c->win, n);           /* (typed: taken at once) */
    for (i = 0; i < n; i++) {
        u8 b = d[i];
        if (c->esc) {                           /* (a key's escape sequence: arrows and the like, not kept) */
            if ((b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || b == '~')
                c->esc = 0;
            continue;
        }
        if (b == 27) {
            c->esc = 1;
            continue;
        }
        if (b == 3) {
            nc_echo(c, "^C\r\n", 4);
            stream_break(c->ch);
            return;
        }
        if (b == 4 || b == 26) {
            if (!c->line_n) {
                c->in_eof = 1;
                stream_at(timer_ticks());
            } else {
                nc_input(c, c->line, c->line_n, 0);
                c->line_n = 0;
            }
            continue;
        }
        if (b == '\n' && c->last_cr) {
            c->last_cr = 0;
            continue;
        }
        c->last_cr = b == '\r';
        if (b == '\r' || b == '\n') {
            nc_echo(c, "\r\n", 2);
            c->line[c->line_n++] = '\n';
            nc_input(c, c->line, c->line_n, 0);
            c->line_n = 0;
        } else if (b == 8 || b == 127) {
            if (c->line_n) {
                c->line_n--;
                nc_echo(c, "\b \b", 3);
            }
        } else if ((b >= 32 || b == '\t') && c->line_n < sizeof c->line - 1) {
            c->line[c->line_n++] = b;
            nc_echo(c, (const char *)&b, 1);
        }
    }
}

static int nc_end(struct ssh_chan *ch, int code, const char *why)
{
    if (why)
        say(ch, 1, why);
    ssh_chan_exit(ch, (uint32_t)code);
    return 1;
}

static const char *nc_why(int e)
{
    return e == GLOS_E_NET_REFUSED ? "Connection refused" : e == GLOS_E_NET_TIMEOUT ? "Connection timed out"
         : e == GLOS_E_NET_DOWN ? "Network is unreachable" : e == GLOS_E_NET_RESET ? "Connection reset by peer"
         : "No buffer space available";
}

static int nc_turn(struct ssh_chan *ch, void *arg)
{
    struct ncat *c = arg;
    u32 now = timer_ticks(), got = 0, state = 0, w, tx_room;
    char b[200], a[16];
    int e;
    if (stream_broken(ch))
        return nc_end(ch, 1, 0);
    if (c->look >= 0) {                         /* the name being looked up */
        u8 ip[4];
        int k = net_lookup_poll(c->look, ip);
        if (!k) {
            stream_at(now + 32);
            return 0;
        }
        c->look = -1;
        if (k < 0) {
            ksnprintf(b, sizeof b, "nc: getaddrinfo for host \"%s\" port %u: Name or service not known\n", c->host,
                      (unsigned)c->port);
            return nc_end(ch, 1, b);
        }
        c->ip = ip[0] | (u32)ip[1] << 8 | (u32)ip[2] << 16 | (u32)ip[3] << 24;
    }
    if (!c->started) {
        c->started = 1;
        c->last = now;
        if (c->listen && !c->udp) {
            if ((e = sock_listen(c->k, c->port, 1, 0, &c->lid)) != 0)
                return nc_end(ch, 1, e == GLOS_E_NET_REFUSED ? "nc: Address already in use\n"
                                                             : "nc: no network, or no room for the port\n");
        } else if ((e = c->udp ? sock_dgram(c->k, c->listen ? c->port : 0, 0, &c->id)
                               : sock_connect(c->k, c->ip, c->port, 0, 0, &c->id)) != 0) {
            if (c->listen)
                return nc_end(ch, 1, "nc: Address already in use\n");
            ksnprintf(b, sizeof b, "nc: connect to %s port %u (%s) failed: %s\n", c->host, (unsigned)c->port,
                      c->udp ? "udp" : "tcp", nc_why(e));
            return nc_end(ch, 1, b);
        }
        if (c->listen && c->verbose) {
            ksnprintf(b, sizeof b, "Listening on 0.0.0.0 %u\n", (unsigned)c->port);
            say(ch, 1, b);
        }
        if (c->udp && !c->listen) {
            c->peer = c->ip, c->peer_port = c->port, c->peer_set = 1, c->open = 1;
            if (c->verbose) {
                ksnprintf(b, sizeof b, "Connection to %s %u port [udp/*] succeeded!\n", c->host, (unsigned)c->port);
                say(ch, 1, b);
            }
            if (c->zero)
                return nc_end(ch, 0, 0);
        }
    }
    if (c->lid) {                               /* -l: waiting for the connection */
        u32 addr, port;
        if ((e = sock_accept(c->k, c->lid, 0, 0, &c->id, &addr, &port)) != 0) {
            stream_at(now + 16);
            return 0;
        }
        sock_close(c->k, c->lid, 0);
        c->lid = 0;
        c->open = 1;
        c->last = now;
        if (c->verbose) {
            ksnprintf(a, sizeof a, "%u.%u.%u.%u", (unsigned)(addr & 0xFF), (unsigned)(addr >> 8 & 0xFF),
                      (unsigned)(addr >> 16 & 0xFF), (unsigned)(addr >> 24));
            ksnprintf(b, sizeof b, "Connection received on %s %u\n", a, (unsigned)port);
            say(ch, 1, b);
        }
    }
    if (!c->udp && !c->open) {                  /* connecting */
        if (sock_state(c->k, c->id, &w, &state, &tx_room) != 0)
            return nc_end(ch, 1, "nc: the connection has gone\n");
        if (state == GLOS_NETS_FAILED) {
            e = sock_recv(c->k, c->id, 0, (u32)c->out, sizeof c->out, 0, &got, &state);
            ksnprintf(b, sizeof b, "nc: connect to %s port %u (tcp) failed: %s\n", c->host, (unsigned)c->port, nc_why(e));
            return nc_end(ch, 1, b);
        }
        if (state == GLOS_NETS_CONNECTING) {
            if (c->wait && now - c->last >= c->wait) {
                ksnprintf(b, sizeof b, "nc: connect to %s port %u (tcp) timed out: Operation now in progress\n",
                          c->host, (unsigned)c->port);
                return nc_end(ch, 1, b);
            }
            stream_at(now + 16);
            return 0;
        }
        c->open = 1;
        c->last = now;
        if (c->verbose) {
            ksnprintf(b, sizeof b, "Connection to %s %u port [tcp/*] succeeded!\n", c->host, (unsigned)c->port);
            say(ch, 1, b);
        }
        if (c->zero)
            return nc_end(ch, 0, 0);
    }
    while (c->in_n && (!c->udp || c->peer_set)) {       /* the input out */
        u32 k = NC_RING - c->in_at < c->in_n ? NC_RING - c->in_at : c->in_n, taken = 0;
        if (c->udp) {
            if (k > 1472)
                k = 1472;
            if (sock_sendto(c->k, c->id, 0, (u32)(c->ring + c->in_at), k, 0, c->peer, c->peer_port) != 0)
                break;
            taken = k;
        } else if (sock_send(c->k, c->id, 0, (u32)(c->ring + c->in_at), k, 0, &taken) != 0 || !taken) {
            break;
        }
        c->in_at = (c->in_at + taken) % NC_RING;
        c->in_n -= taken;
        {
            u32 o = taken < c->owed ? taken : c->owed;
            c->owed -= o;
            if (o && c->win)
                ssh_chan_consumed(c->win, o);
        }
        c->last = now;
    }
    if (c->in_eof && !c->in_n && !c->shut && !c->udp) {
        sock_shutdown(c->k, c->id);             /* (the input has ended: so does this side) */
        c->shut = 1;
    }
    while (ssh_chan_pending(ch) < ROOM) {       /* what came back, to the output */
        if (c->udp) {
            u32 len, from, port;
            if (sock_recvfrom(c->k, c->id, 0, (u32)c->out, sizeof c->out, 0, &got, &len, &from, &port) != 0)
                break;
            if (!c->peer_set)                   /* (-l -u: the first sender is answered) */
                c->peer = from, c->peer_port = port, c->peer_set = 1;
        } else {
            if ((e = sock_recv(c->k, c->id, 0, (u32)c->out, sizeof c->out, 0, &got, &state)) != 0) {
                ksnprintf(b, sizeof b, "nc: read(net): %s\n", nc_why(e));
                return nc_end(ch, 1, b);
            }
            if (!got) {
                if (state == GLOS_NETS_CLOSED)  /* the other end has closed, and all it sent is out */
                    return nc_end(ch, 0, 0);
                break;
            }
        }
        ssh_chan_write(ch, 0, c->out, got);
        c->last = now;
    }
    if (c->wait && now - c->last >= c->wait)    /* -w: idle that long */
        return nc_end(ch, 0, 0);
    stream_at(now + (c->in_n || ssh_chan_pending(ch) >= ROOM ? 4 : 16));
    return 0;
}

/* nc [-46NnvuzC] [-w s] [-q s] [-l] [-p port] [host] port */
static void nc_cmd(struct ssh_chan *ch, const char *a)
{
    static const char usage[] = "usage: nc [-v] [-u] [-z] [-w timeout] host port\n"
                                "       nc -l [-v] [-u] [-p] port\n";
    struct ncat *c = kmalloc(sizeof *c);
    char word[64], words[2][64];
    int n = 0, bad = 0, i;
    u32 v;
    if (!c || !(c->ring = kmalloc(NC_RING))) {
        kfree(c);
        say(ch, 1, "nc: no memory\n");
        ssh_chan_exit(ch, 1);
        return;
    }
    {
        u8 *ring = c->ring;
        memset(c, 0, sizeof *c);
        c->ring = ring;
    }
    c->look = -1;
    while (*a && !bad) {
        while (*a == ' ')
            a++;
        for (i = 0; a[i] && a[i] != ' ' && i < (int)sizeof word - 1; i++)
            word[i] = a[i];
        word[i] = 0;
        a = next_word(a);
        if (!word[0])
            break;
        if (word[0] == '-' && word[1]) {
            const char *f;
            for (f = word + 1; *f && !bad; f++) {
                if (*f == 'w' || *f == 'q' || *f == 'p' || *f == 'i') {     /* (a number: the rest, or the next) */
                    const char *p = f[1] ? f + 1 : a;
                    for (v = 0, i = 0; *p >= '0' && *p <= '9' && i < 6; p++, i++)
                        v = v * 10 + (u32)(*p - '0');
                    if (!i || (*p && *p != ' ')) {
                        bad = 1;
                        break;
                    }
                    if (*f == 'w')
                        c->wait = v ? v * 1024 : 1;
                    else if (*f == 'p')
                        c->port = v;
                    if (!f[1])
                        a = next_word(a);
                    break;
                }
                if (*f == 'l')
                    c->listen = 1;
                else if (*f == 'u')
                    c->udp = 1;
                else if (*f == 'z')
                    c->zero = 1;
                else if (*f == 'v')
                    c->verbose = 1;
                else if (*f != '4' && *f != 'n' && *f != 'N' && *f != 'd' && *f != 'k')
                    bad = 1;
            }
        } else if (n < 2) {
            ksnprintf(words[n], sizeof words[n], "%s", word);
            n++;
        } else {
            bad = 1;
        }
    }
    if (!bad && c->listen) {                    /* nc -l port, nc -l -p port */
        if (n == 1) {
            for (v = 0, i = 0; words[0][i] >= '0' && words[0][i] <= '9' && i < 6; i++)
                v = v * 10 + (u32)(words[0][i] - '0');
            bad = words[0][i] != 0 || !i || c->port;
            c->port = v;
        } else {
            bad = n != 0;
        }
    } else if (!bad) {
        bad = n != 2;
        if (!bad) {
            for (v = 0, i = 0; words[1][i] >= '0' && words[1][i] <= '9' && i < 6; i++)
                v = v * 10 + (u32)(words[1][i] - '0');
            bad = words[1][i] != 0 || !i;
            c->port = v;
            ksnprintf(c->host, sizeof c->host, "%s", words[0]);
        }
    }
    if (bad || !c->port || c->port > 65535) {
        say(ch, 1, bad ? usage : "nc: port number invalid\n");
        ssh_chan_exit(ch, 1);
        kfree(c->ring);
        kfree(c);
        return;
    }
    if (!(c->k = sock_kernel())) {
        say(ch, 1, "nc: no memory\n");
        ssh_chan_exit(ch, 1);
        kfree(c->ring);
        kfree(c);
        return;
    }
    if (!c->listen) {
        unsigned long ip;
        if (cfg_ip4(c->host, &ip) && !*cfg_ip4(c->host, &ip))
            c->ip = (u32)ip;
        else if ((c->look = net_lookup_start(c->host)) < 0) {
            say(ch, 1, "nc: the name can't be looked up now\n");
            ssh_chan_exit(ch, 1);
            kfree(c->ring);
            kfree(c);
            return;
        }
    }
    c->ch = ch;
    nc_borrow(ch, c);                           /* (its input: the channel's, held; or its shell's) */
    if (stream_add(ch, nc_turn, nc_drop, c) != 0) {
        say(ch, 1, "busy: too many commands under way\n");
        ssh_chan_exit(ch, 1);
        nc_drop(c);
        return;
    }
    stream_at(timer_ticks());
}

/* glos time sync (M10): SNTP asked again at once; the time once it has answered, within 30 s. */
struct tsync {
    u32 sets, until;
};

static int tsync_turn(struct ssh_chan *ch, void *arg)
{
    struct tsync *t = arg;
    char b[400];
    if (clock_sets() == t->sets && (s32)(timer_ticks() - t->until) < 0) {
        stream_at(timer_ticks() + 64);
        return 0;
    }
    if (clock_sets() == t->sets) {
        say(ch, 1, "glos time: no answer from the time server\n");
        ssh_chan_exit(ch, 1);
    } else {
        clock_text(b, sizeof b);
        say(ch, 0, b);
        ssh_chan_exit(ch, 0);
    }
    return 1;
}

/* glos time set YYYY-MM-DDTHH:MM:SS[Z]: UTC with the Z, local time without; 0, or -1. */
static int time_parse(const char *p, u32 *utc)
{
    struct tz_tm tm;
    int v[6], i;
    for (i = 0; i < 6; i++) {
        int n = 0, d = 0;
        while (*p >= '0' && *p <= '9' && d < 4)
            n = n * 10 + (*p++ - '0'), d++;
        if (!d || (i < 5 && *p != "--T::"[i]))
            return -1;
        if (i < 5)
            p++;
        v[i] = n;
    }
    if ((*p && strcmp(p, "Z")) || v[0] < 1980 || v[0] > 2105 || v[1] < 1 || v[1] > 12 || v[2] < 1 || v[2] > 31
        || v[3] > 23 || v[4] > 59 || v[5] > 59)
        return -1;
    tm.year = v[0], tm.mon = v[1], tm.day = v[2], tm.hour = v[3], tm.min = v[4], tm.sec = v[5];
    *utc = *p ? tz_join(&tm) : clock_from_local(tz_join(&tm));
    return 0;
}

/* glos log --follow: the COM1 mirror from its last 16 KB on, until the
   client goes. The log is looked at sixteen times a second. */
static int follow_turn(struct ssh_chan *ch, void *arg)
{
    static char buf[2048];
    u32 *pos = arg, n;
    while (ssh_chan_pending(ch) < ROOM && (n = klog_from(pos, buf, sizeof buf)) != 0)
        ssh_chan_write(ch, 0, (const uint8_t *)buf, n);
    stream_at(timer_ticks() + 64);
    return 0;
}

static void plain_drop(void *arg) { kfree(arg); }

/* glos stat: one line of JSON. Counters count from GLOS's start; ticks are
   1024 to the second. */
static u32 stat_line(char *b, u32 max)
{
    u32 n = 0, i;
    n += (u32)ksnprintf(b + n, max - n, "{\"ticks\":%u,\"hz\":1024,\"caught_up\":%u,\"threads\":{", timer_ticks(),
                        timer_caught_up());
    n += sched_stat(b + n, max - n);
    n += (u32)ksnprintf(b + n, max - n, "},\"mem\":{\"total_kb\":%u,\"free_kb\":%u,\"heap_kb\":%u,\"heap_live_kb\":%u,"
                        "\"cache_kb\":%u},\"irq\":[", pmm_total_frames() * 4, mm_avail_frames() * 4, kheap_bytes() / 1024,
                        kheap_live_bytes() / 1024, cache_kb());
    for (i = 0; i < 16; i++)
        n += (u32)ksnprintf(b + n, max - n, "%s%u", i ? "," : "", cpu_irq_count((int)i));
    n += (u32)ksnprintf(b + n, max - n, "],\"vm\":{\"gp\":%u,\"int\":%u,\"irq\":%u},\"net\":", vm.n_gp, vm.n_int, vm.n_irq);
    n += net_stat(b + n, max - n, 1);
    n += (u32)ksnprintf(b + n, max - n, ",\"session\":");
    n += session_stat(b + n, max - n);
    n += (u32)ksnprintf(b + n, max - n, ",\"dpmi\":");
    n += dpmi_stat(b + n, max - n);
    n += (u32)ksnprintf(b + n, max - n, ",\"apps\":");
    n += app_stat(b + n, max - n);
    n += (u32)ksnprintf(b + n, max > n ? max - n : 0, ",\"shlib\":");       /* (the shared libraries' copies) */
    n += shlib_stat(b + n, max > n ? max - n : 0);
    n += (u32)ksnprintf(b + n, max > n ? max - n : 0, ",\"temp\":");    /* (the CPU's and a Super-I/O's: no SMBus) */
    n += hwmon_json(b + n, max > n ? max - n : 0);
    n += (u32)ksnprintf(b + n, max > n ? max - n : 0, "}\n");
    return n < max ? n : max;
}

/* glos stat --follow: a line a second. */
static int stat_turn(struct ssh_chan *ch, void *arg)
{
    static char line[4096];
    u32 *next = arg, now = timer_ticks();
    if ((s32)(now - *next) >= 0 && ssh_chan_pending(ch) < ROOM) {
        ssh_chan_write(ch, 0, (const uint8_t *)line, stat_line(line, sizeof line));
        *next = now + 1024;
    }
    stream_at(*next);
    return 0;
}

static u32 reboot_at;                           /* glos reboot: the tick to reset at; 0: no */
/* glos reboot, and glos restart where GLOS is DOS's shell (natively always): asked at this tick (0: not). The apps
   end first, as glos exit ends them (app_exit_turn: asked to end, five seconds, then ended), so that their files
   are closed and written; the PC resets once none is left, or after REBOOT_WAIT. Natively a restart went straight
   to the reset and the apps' ends were never logged (N7's apps case, balanced: 42 starts, 40 ends, 2026-11-29). */
static u32 reboot_asked;
/* (15 s: three times the apps' five-second grace, so that a kill and its end line are in before the reset on a
   loaded PC too; the wait ends as soon as none is left. 6 s missed two apps' ends in the apps case among eight
   emulators on devserver, ROSS's gate, 2026-12-04) */
#define REBOOT_WAIT (15 * 1024)

static void reboot_ask(void)
{
    if (!reboot_asked && !reboot_at) {
        reboot_asked = timer_ticks() | 1;
        kprintf("GLOS-REBOOT asked apps=%u\n", app_count());
    }
}

/* (2.40) "May we end?" (docs/v1/end-session.md, kernel/app/endsess.c): glos reboot, glos restart and glos exit ask
   the apps first; the command's channel waits for their answers (a stream: end_turn), then ends GLOS as before, or
   says who refused and exits 2. --force skips the asking. Ctrl+C or the channel's close drops it: nothing ends. */
enum { ENDGO_REBOOT, ENDGO_RESTART, ENDGO_EXIT, ENDGO_POWEROFF };     /* (two bits of end_turn's arg) */
static const char *const end_cmd[] = { "glos reboot", "glos restart", "glos exit", "glos poweroff" };

static void end_go(struct ssh_chan *ch, u32 what)
{
    starts_deliberate();                        /* (the owner, 12-20: a deliberate end isn't a start that died) */
    if (what == ENDGO_REBOOT) {
        ssh_chan_exit(ch, 0);
        reboot_ask();                           /* (the apps' ends first; then half a second for the reply) */
    } else if (what == ENDGO_RESTART) {
        /* GLOS leaves with 200 and the stub starts GLOS's own boot sector again, without the BIOS
           (loader/stub.asm native_end; glos reboot is the reset): a PC whose boot manager starts another
           system by default comes back to GLOS. Only where that sector is GLOS's (BI_F_NOSOFT: k_exec) */
        say(ch, 0, "GLOS restarts (its own start, without the BIOS's).\n");
        ssh_chan_exit(ch, 0);
        agent_exit(1024, AGENT_RESTART);        /* (a second for the reply: p4cuda's, 2026-12-10, never came in
                                                   half of one, the network stopped first) */
    } else if (what == ENDGO_POWEROFF) {        /* (glos poweroff: GLOS leaves as glos exit does, then ACPI's S5
                                                   at vm_leave's end, every device left and the disks' caches
                                                   flushed: power.c; without \_S5 the stub's stop) */
        say(ch, 0, power_can_off() ? "GLOS ends and turns the PC off (ACPI's S5).\n"
                                   : "GLOS ends; this PC can't be turned off by GLOS (no ACPI \\_S5): it stops "
                                     "for you to switch it off.\n");
        ssh_chan_exit(ch, 0);
        agent_exit(512, AGENT_POWEROFF);
    } else {                                    /* (glos exit: GLOS leaves with 0, and the stub stops the PC:
                                                   native_end) */
        ssh_chan_exit(ch, 0);
        agent_exit(512, 0);                     /* half a second for the reply */
    }
}

/* Lines from news ('\n' after each), each said as "<cmd>: LINE" on the command's output (Desktop, 12-18: the Start
   menu's Files reads its job's output, for its own "Waiting for Notepad..." and End anyway = --force). */
static void end_say_lines(struct ssh_chan *ch, u32 what, const char *news)
{
    char one[96], t[120];
    while (*news) {
        const char *nl = strchr(news, '\n');
        u32 len = nl ? (u32)(nl - news) : (u32)strlen(news);
        u32 k = len < sizeof one - 1 ? len : sizeof one - 1;    /* (ksnprintf has no precision) */
        memcpy(one, news, k);
        one[k] = 0;
        ksnprintf(t, sizeof t, "%s: %s\n", end_cmd[what], one);
        say(ch, 0, t);
        news += len + (nl != 0);
    }
}

/* The DOS programs that would be ended unasked (agent_ps's and ndm_jobs's lines, "job N STATE[ app| machine][ killing]
   LINE", but an app's: an app is asked, Desktop 12-19), as "<cmd>: running: LINE (job N)" (ch 0: counted, not said),
   for the Start menu to name them before it asks "end them?". How many: glos reboot refuses while any run. */
static u32 end_running(struct ssh_chan *ch, u32 what)
{
    char *buf = kmalloc(0x1800), *p, *q, t[200];
    u32 n, k = 0;
    if (!buf)
        return 0;
    n = agent_ps(buf, 0x0C00);                  /* (the system VM's jobs: "job N STATE[ app][ killing] LINE") */
    buf[n] = 0;
    for (p = buf; *p; p = q) {
        u32 job = 0;
        char *line;
        int app = 0;
        q = strchr(p, '\n');
        if (q)
            *q++ = 0;
        else
            q = p + strlen(p);
        if (strncmp(p, "job ", 4))
            continue;
        for (line = p + 4; *line >= '0' && *line <= '9'; line++)
            job = job * 10 + (u32)(*line - '0');
        while (*line == ' ')
            line++;
        for (;;) {                              /* (the state words, then the command's line) */
            static const char *const words[] = { "queued ", "running ", "app ", "machine ", "killing " };
            u32 w;
            for (w = 0; w < ARRAY_SIZE(words) && strncmp(line, words[w], strlen(words[w])); w++)
                ;
            if (w == ARRAY_SIZE(words))
                break;
            app |= w == 2;
            line += strlen(words[w]);
        }
        if (app)
            continue;                           /* (an app: it answers "may we end?") */
        if (strlen(line) > 140)
            line[140] = 0;                      /* (ksnprintf has no precision) */
        if (ch) {
            ksnprintf(t, sizeof t, "%s: running: %s (job %u)\n", end_cmd[what], line, job);
            say(ch, 0, t);
        }
        k++;
    }
    n = ndm_dos_list(buf, 0x1800 - 1);          /* (the machines': a desktop's or an app's too, "NAME ID") */
    buf[n] = 0;
    for (p = buf; *p; p = q) {
        char *sp;
        q = strchr(p, '\n');
        if (q)
            *q++ = 0;
        else
            q = p + strlen(p);
        if (!(sp = strrchr(p, ' ')))
            continue;
        *sp++ = 0;
        if (ch) {
            ksnprintf(t, sizeof t, "%s: running: %s in machine %s\n", end_cmd[what], p, sp);
            say(ch, 0, t);
        }
        k++;
    }
    kfree(buf);
    return k;
}

static int end_turn(struct ssh_chan *ch, void *arg)
{
    u32 ask = (u32)arg >> 2, what = (u32)arg & 3;
    char names[200], t[260], news[400];
    int r;
    if (stream_broken(ch)) {
        end_drop(ask);
        ksnprintf(t, sizeof t, "%s: stopped: nothing ends\n", end_cmd[what]);
        say(ch, 1, t);
        ssh_chan_exit(ch, 130);
        return 1;
    }
    r = end_poll(ask, names, sizeof names, news, sizeof news);
    end_say_lines(ch, what, news);
    if (r == END_ON) {
        stream_at(timer_ticks() + 128);         /* (an eighth of a second: the answers' deadlines are seconds) */
        return 0;
    }
    if (r == END_ENDING) {
        end_go(ch, what);
        return 1;
    }
    if (r == END_REFUSED)
        ksnprintf(t, sizeof t, "%s: refused by %s\n", end_cmd[what], names);
    else
        ksnprintf(t, sizeof t, "%s: the asking was dropped: nothing ends\n", end_cmd[what]);
    say(ch, 1, t);
    ssh_chan_exit(ch, 2);
    return 1;
}

static void end_turn_drop(void *arg) { end_drop((u32)arg >> 2); }   /* (an asking over already: nothing) */

static void end_begin(struct ssh_chan *ch, u32 why, u32 what)
{
    u32 asked = 0, ask = end_ask(why, &asked);
    char t[160];
    if (!ask) {
        ksnprintf(t, sizeof t, "%s: already asking the apps (another restart or exit waits for their answers)\n",
                  end_cmd[what]);
        say(ch, 1, t);
        ssh_chan_exit(ch, 2);
        return;
    }
    if (stream_add(ch, end_turn, end_turn_drop, (void *)(ask << 2 | what)) != 0) {
        end_drop(ask);
        ksnprintf(t, sizeof t, "%s: too many commands are waiting: try again\n", end_cmd[what]);
        say(ch, 1, t);
        ssh_chan_exit(ch, 1);
        return;
    }
    if (asked) {                                /* (none: nothing said, as before 2.40) */
        ksnprintf(t, sizeof t, "%s: asking %u program%s\n", end_cmd[what], asked, asked == 1 ? "" : "s");
        say(ch, 0, t);
    }
    stream_at(timer_ticks());                   /* (no app to ask: at once) */
}

/* glos gdb (kernel/dbg/gdbprog.c): gdb's channel, a direct-tcpip one to GDBP_PORT. */
static struct ssh_chan *gdb_chan;

/* glos disk (the shell's DISK: kernel/disk/diskcmd.c): the work is a thread's; what it says, as it says it. */
static int disk_turn(struct ssh_chan *ch, void *arg)
{
    static u8 piece[4096];
    char b[512];
    u32 n;
    int code = 0, done = diskcmd_done(arg, &code);      /* (asked first: what it said before its end is all read) */
    while ((n = diskcmd_read(arg, b, sizeof b)) != 0)
        ssh_chan_write(ch, diskcmd_errors_apart(arg), (const uint8_t *)b, n);
    while (ssh_chan_pending(ch) < ROOM && (n = diskcmd_data(arg, piece, sizeof piece)) != 0)   /* (a DD's bytes) */
        ssh_chan_write(ch, 0, piece, n);
    if (!done || ssh_chan_pending(ch) >= ROOM)  /* (more of its bytes may wait for room: the next turn) */
        return 0;
    ssh_chan_exit(ch, (uint32_t)code);
    return 1;
}

static void disk_drop(void *arg) { diskcmd_free(arg); }

/* glos ndos (the shell's NDOS: kernel/vm/ndcmd.c): a native machine's volume and programs; what they say as they
   say it, the command's exit code (a program's: its 4Ch). */
static int ndos_turn(struct ssh_chan *ch, void *arg)
{
    char b[512];
    u32 n;
    int code = 0, done = ndcmd_done(arg, &code);        /* (asked first: what it said before its end is all read) */
    while ((n = ndcmd_read(arg, b, sizeof b)) != 0)
        ssh_chan_write(ch, 0, (const uint8_t *)b, n);
    if (!done)
        return 0;
    ssh_chan_exit(ch, (uint32_t)code);
    return 1;
}

static void ndos_drop(void *arg) { ndcmd_free(arg); }

static void gdb_send(const u8 *d, u32 n)
{
    if (gdb_chan)
        ssh_chan_write(gdb_chan, 0, d, n);
}

/* The built-in commands, and DOS command lines for the agent. */
static int shell_line(struct ssh_chan *ch, const char *line);

/* cmd begins with `what` (small letters), in either case: the shell passes a command's words as they were typed. */
static int ci_starts(const char *cmd, const char *what)
{
    for (; *what; cmd++, what++)
        if ((*cmd >= 'A' && *cmd <= 'Z' ? *cmd + 32 : *cmd) != *what)
            return 0;
    return 1;
}
static const struct ssh_ops ops;

static void ssh_cmd(struct ssh_chan *ch, const char *cmd);

/* (2026-12-18) A line with a pipe or a redirection outside quotes: |, < or >. */
static int has_ops(const char *p)
{
    int quoted = 0;
    for (; *p; p++)
        if (*p == '"')
            quoted = !quoted;
        else if (!quoted && (*p == '|' || *p == '<' || *p == '>'))
            return 1;
    return 0;
}

/* (the owner's 2026-12-22, "Yes, case-insensitive": GLOS's command words and flags in any case, as DOS's own
   commands take them, so a batch file's GLOS EXIT --FORCE or the shell's SHUTDOWN --END-DOS works) The line as the
   dispatcher below compares it: "glos" and the command's word lowered; after it a word lowered only if it is one of
   GLOS's own flags or sub-command words (fold_words: a command's data, a path, a value, a name, keeps its case);
   glos run's leading flags only (its program's command line is the program's, as typed); glos type, echo, key,
   mouse and secrets nothing after their word (keys to type, words to say, data, a password). A new flag or
   sub-command word goes into fold_words too. */
static const char *const fold_words[] = {
    "--check", "--force", "--end-dos", "--update", "--follow", "--stub", "--raw", "--text", "--fps", "--seconds",
    "--exclusive", "--direct", "--app", "--profile", "--env", "--cwd",
    "usual", "drop", "lbas", "eject", "pair", "real", "usb", "rerate", "bench", "clear", "demo", "sync", "cable",
    "client", "resolve", "server", "linger", "set", "line", "get", "unset", "describe", "sections", "stop", "start",
    "on", "off", "storm", "latency",
};

static char lower_ch(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

static int fold_known(const char *w, u32 n)    /* its lowered form one of fold_words */
{
    u32 i, k;
    for (i = 0; i < sizeof fold_words / sizeof fold_words[0]; i++) {
        for (k = 0; k < n && fold_words[i][k] && lower_ch(w[k]) == fold_words[i][k]; k++) ;
        if (k == n && !fold_words[i][k])
            return 1;
    }
    return 0;
}

static const char *fold_cmd(const char *cmd, char *buf, u32 room)
{
    u32 n = strlen(cmd), i, k, w;
    int run, free_text;
    if (n >= room || n < 4 || lower_ch(cmd[0]) != 'g' || lower_ch(cmd[1]) != 'l' || lower_ch(cmd[2]) != 'o'
        || lower_ch(cmd[3]) != 's' || (cmd[4] && cmd[4] != ' '))
        return cmd;
    memcpy(buf, cmd, n + 1);
    for (i = 0; i < 4; i++)
        buf[i] = lower_ch(buf[i]);
    for (i = 4; buf[i] == ' '; i++) ;
    for (w = i; buf[i] && buf[i] != ' '; i++)    /* the command's word */
        buf[i] = lower_ch(buf[i]);
    k = i - w;
    run = k == 3 && !memcmp(buf + w, "run", 3);
    free_text = (k == 4 && (!memcmp(buf + w, "type", 4) || !memcmp(buf + w, "echo", 4)))
                || (k == 3 && !memcmp(buf + w, "key", 3)) || (k == 5 && !memcmp(buf + w, "mouse", 5))
                || (k == 7 && !memcmp(buf + w, "secrets", 7));
    while (!free_text && buf[i]) {
        for (; buf[i] == ' '; i++) ;
        if (!buf[i] || buf[i] == '"')           /* (a quoted part: data, as typed) */
            break;
        for (w = i; buf[i] && buf[i] != ' '; i++) ;
        if (run && buf[w] != '-')               /* (glos run: its program from here) */
            break;
        if (fold_known(buf + w, i - w)) {
            for (k = w; k < i; k++)
                buf[k] = lower_ch(buf[k]);
            if (run && ((i - w == 9 && !memcmp(buf + w, "--profile", 9))      /* (its name as given; --env's and */
                        || (i - w == 5 && (!memcmp(buf + w, "--env", 5) || !memcmp(buf + w, "--cwd", 5))))) {   /* --cwd's too) */
                for (; buf[i] == ' '; i++) ;
                for (; buf[i] && buf[i] != ' '; i++) ;
            }
        } else if (run) {
            break;
        }
    }
    return buf;
}

static int k_exec(struct ssh_chan *ch, const char *cmd)
{
    static char ver[80];
    static char folded[512];                    /* (sshd's thread's alone: one command at a time here) */
    if (!ver[0])                                /* (GLOS's version, its API's, and the day it was built) */
        ksnprintf(ver, sizeof ver, "GLOS %s (API %d.%d, built %s)\n", GLOS_RELEASE, GLOS_MAJOR, GLOS_MINOR, __DATE__);
    cmd = fold_cmd(cmd, folded, sizeof folded);
    kprintf("GLOS-SSH exec=\"%s\"\n", !strncmp(cmd, "glos secrets ", 13) ? "glos secrets ..." : cmd);   /* (its words
                                                   may be a password: not for the log) */
    if (!strncmp(cmd, "glos ", 5) && strncmp(cmd, "glos run", 8) && strncmp(cmd, "glos secrets ", 13)
        && strncmp(cmd, "glos type ", 10) && strncmp(cmd, "glos echo ", 10) && strncmp(cmd, "glos key ", 9)
        && strncmp(cmd, "glos mouse ", 11) && has_ops(cmd)) {      /* (glos type's text is keys to type, glos echo's
                                                   words to say, key's and mouse's lists data: never the shell's |, <
                                                   and >. Loop A sshc types "ssh ... || echo status %errorlevel%",
                                                   which went to the shell as an || of its own, 12-18) */
        /* (2026-12-18, DOS-Ports': `glos log | find "GLOS-SSH refuse"` said "no such command") A glos command with a
           pipe or a redirection: the shell's line, whose GLOS built-in runs the command as below, with |, < and >
           around it as around any command (S4b). Not glos run's (its command line the program's, as typed), nor
           glos secrets' (its words may be a password: never a temporary file's). */
        if (shell_line(ch, cmd) != 0) {
            say(ch, 1, "glos: busy\n");
            ssh_chan_exit(ch, 126);
        }
        return 0;
    }
    if (strncmp(cmd, "glos ", 5) && strcmp(cmd, "glos")) {
        const char *p;
        for (p = cmd; *p && *p != '<' && *p != '>' && *p != '|' && *p != '&' && *p != '%'; p++)
            ;
        if (!*p && (cmd[0] == 'n' || cmd[0] == 'N') && (cmd[1] == 'c' || cmd[1] == 'C') && (cmd[2] == ' ' || !cmd[2])) {
            nc_cmd(ch, cmd[2] ? cmd + 3 : "");  /* (C3d) nc with no redirection: on this channel itself, its input
                                                   all nc's from the first byte (the shell's would type some ahead) */
            return 0;
        }
        if (shell_line(ch, cmd) != 0) {         /* (GLOS's shell runs the line: docs/v1/shell.md, S2b) */
            say(ch, 1, "glos: busy\n");
            ssh_chan_exit(ch, 126);
        }
        return 0;
    }
    if (!strncmp(cmd, "glos run", 8) && (cmd[8] == ' ' || !cmd[8])) {
        const char *p = cmd + 8;                /* glos run [--exclusive|--app] [--direct] [--profile NAME]
                                                   [--cwd DIR] [--env NAME=VALUE]... COMMAND */
        char prof[16], dir[80];
        static char env[512];                   /* (one ssh thread: its strings, NUL after each, one more) */
        int direct = 0, excl = 0;
        u32 n, ne = 0;
        prof[0] = dir[0] = 0;
        env[0] = env[1] = 0;
        for (;;) {
            while (*p == ' ')
                p++;
            if (!strncmp(p, "--exclusive", 11) && (p[11] == ' ' || !p[11])) {
                excl = 1;                       /* a session, even if the program asks to be an app (M6) */
                p += 11;
            } else if (!strncmp(p, "--direct", 8) && (p[8] == ' ' || !p[8])) {
                direct = 1;
                p += 8;
            } else if (!strncmp(p, "--app", 5) && (p[5] == ' ' || !p[5])) {
                excl = 2;                       /* an app, though the program never asks to be one (M6 B) */
                p += 5;
            } else if (!strncmp(p, "--cwd ", 6)) {
                /* (2026-12-30, DOS-GL's run.py: an app's job had no folder but a batch file's CD, and GLOS's apps
                   must be the loader's children, not COMMAND.COM's: GLOS-APP refuse why=parent) The drive and
                   folder it starts in (a folder that isn't there: the job not run, 126, and said) */
                for (p += 6; *p == ' '; p++) ;
                for (n = 0; p[n] && p[n] != ' ' && n < sizeof dir - 1; n++)
                    dir[n] = p[n];
                dir[n] = 0;
                if (!n || (p[n] && p[n] != ' ')) {
                    say(ch, 1, "glos run: --cwd DIR (a drive and folder, no spaces, 79 characters at most)\n");
                    ssh_chan_exit(ch, 2);
                    return 0;
                }
                p += n;
            } else if (!strncmp(p, "--env ", 6)) {
                /* (... and no environment but a batch file's SET) NAME=VALUE added to the job's environment, over
                   what it inherits (its value to the next space; its name upper-cased, as SET makes it) */
                const char *e;
                u32 k;
                for (p += 6; *p == ' '; p++) ;
                for (e = p; *e && *e != ' ' && *e != '='; e++) ;
                for (n = 0; p[n] && p[n] != ' '; n++) ;
                if (e == p || *e != '=' || ne + n + 2 > sizeof env) {
                    say(ch, 1, ne + n + 2 > sizeof env && e != p && *e == '='
                                   ? "glos run: --env: the strings are 510 characters at most in all\n"
                                   : "glos run: --env NAME=VALUE (the value to the next space)\n");
                    ssh_chan_exit(ch, 2);
                    return 0;
                }
                for (k = 0; k < n; k++)
                    env[ne + k] = p + k < e && p[k] >= 'a' && p[k] <= 'z' ? (char)(p[k] - 32) : p[k];
                ne += n;
                env[ne++] = 0;
                env[ne] = 0;
                p += n;
            } else if (!strncmp(p, "--profile ", 10)) {
                for (p += 10; *p == ' '; p++) ;
                for (n = 0; p[n] && p[n] != ' ' && n < sizeof prof - 1; n++)
                    prof[n] = p[n];
                prof[n] = 0;
                p += n;
                if (!session_profile_known(prof)) {
                    say(ch, 1, "glos run: no [program ");
                    say(ch, 1, prof);
                    say(ch, 1, "] in GLOS.CFG\n");
                    ssh_chan_exit(ch, 2);
                    return 0;
                }
            } else {
                break;
            }
        }
        if (!*p || *p == '-') {
            say(ch, 1, "glos run: usage: glos run [--exclusive|--app] [--direct] [--profile NAME] [--cwd DIR] "
                       "[--env NAME=VALUE]... COMMAND\n");
            ssh_chan_exit(ch, 2);
        } else if (agent_post_run(ch, p, direct, excl, prof, dir, env) != 0) {
            say(ch, 1, "glos: busy\n");
            ssh_chan_exit(ch, 126);
        }
        return 0;
    }
    if (!strncmp(cmd, "glos com real ", 14)) {    /* (U9's test: the next machines' COMN on the PC's COMN; off) */
        extern int ndm_com_real;
        char b[96];
        ndm_com_real = cmd[14] >= '1' && cmd[14] <= '4' && !cmd[15] ? cmd[14] - '0' : 0;
        ksnprintf(b, sizeof b, ndm_com_real ? "com: COM%d of machines started from now on the PC's COM%d\n"
                                            : "com: no machine's port on the PC's from now\n", ndm_com_real, ndm_com_real);
        say(ch, 0, b);
        ssh_chan_exit(ch, 0);
        return 0;
    }
    if (!strncmp(cmd, "glos com usb ", 13)) {     /* (U9 part 2's test, until the line layer's mapping: glos com usb
                                                   N COMk, USBn the PC's COMk for machines started from now; N off) */
        extern int ndm_com_usb[];
        char b[96];
        int n = cmd[13] >= '1' && cmd[13] <= '4' && cmd[14] == ' ' ? cmd[13] - '0' : 0;
        const char *a = cmd + 15;

        if (!n || !(!strcmp(a, "off") || ((a[0] == 'C' || a[0] == 'c') && a[3] >= '1' && a[3] <= '4' && !a[4]))) {
            say(ch, 1, "glos com usb N COM1-COM4|off\n");
            ssh_chan_exit(ch, 2);
            return 0;
        }
        ndm_com_usb[n - 1] = a[0] == 'o' ? 0 : a[3] - '0';
        ksnprintf(b, sizeof b, ndm_com_usb[n - 1] ? "com: USB%d is the PC's COM%d for machines started from now\n"
                                                 : "com: USB%d no COM port's\n", n, ndm_com_usb[n - 1]);
        say(ch, 0, b);
        ssh_chan_exit(ch, 0);
        return 0;
    }
    if (!strcmp(cmd, "glos com pair on") || !strcmp(cmd, "glos com pair off")) {   /* (U9's test: machines
                                                   started from now have COM3 and COM4 joined by a null-modem cable) */
        extern int ndm_com_pair;
        ndm_com_pair = cmd[14] == 'o' && cmd[15] == 'n';
        say(ch, 0, ndm_com_pair ? "com: COM3 and COM4 joined in machines started from now\n"
                                : "com: COM3 and COM4 to the log in machines started from now\n");
        ssh_chan_exit(ch, 0);
        return 0;
    }
    if (!strcmp(cmd, "glos irq")) {               /* (D4) each interrupt line: edge or level, whose, its counts, its
                                                   state, its devices and their keepers (v86.c's vm_irq_report) */
        char *t = kmalloc(4096);                /* (12-24: the vpic, dos-last and ide lines after the lines') */
        if (t) {
            vm_irq_report(t, 4096);
            say(ch, 0, t);
            kfree(t);
        }
        ssh_chan_exit(ch, t ? 0 : 1);
        return 0;
    }
    if (!strcmp(cmd, "glos crypto")) {            /* the crypto's known answers and times (kat.c), now: /SELFTEST's
                                                   line without its boot (the real 486's ML-KEM). Seconds on a 486,
                                                   this thread's: the other sessions wait meanwhile */
        char t[160];
        u32 crypto_selftest(char *line, u32 room);
        u32 bad = crypto_selftest(t, sizeof t);
        say(ch, 0, t);
        ssh_chan_exit(ch, bad ? 1 : 0);
        return 0;
    }
    if (!strcmp(cmd, "glos tick")) {              /* the kernel's tick count: the gate's probe (M4e) */
        char t[32];
        ksnprintf(t, sizeof t, "ticks=%u hz=1024\n", timer_ticks());
        say(ch, 0, t);
        ssh_chan_exit(ch, 0);
        return 0;
    }
    if (!strcmp(cmd, "glos ver")) {
        say(ch, 0, ver);
        ssh_chan_exit(ch, 0);
    } else if (!strncmp(cmd, "glos echo ", 10)) {
        say(ch, 0, cmd + 10);
        say(ch, 0, "\n");
        ssh_chan_exit(ch, 0);
    } else if (!strcmp(cmd, "glos shot --text")) {
        /* The PC's text screen as text: a line a row (UTF-8, trailing blanks off), then "cursor=COL,ROW". For a
           screen that is no text screen, an error: glos shot has its picture. */
        u8 mode = session_bios_mode(), page = vm_rd8(0x462);
        u32 cols = vm_rd8(0x44A) | (u32)vm_rd8(0x44B) << 8, rows = vm_rd8(0x484) + 1u, x, y;
        int cp = kcfg_region()->codepage ? kcfg_region()->codepage : 437;
        if ((mode != 2 && mode != 3 && mode != 7 && !display_text_wide()) || display_fb() || cols < 40 || cols > 132
            || rows < 25 || rows > 60 || page > 7) {   /* (M10: a VESA text mode GLOS set, its own number in 40:49h) */
            say(ch, 1, "glos shot --text: the screen is not in a text mode (glos shot has its picture)\n");
            ssh_chan_exit(ch, 1);
        } else {
            const u16 *scr = (const u16 *)vm_ptr((mode == 7 ? 0xB0000u : 0xB8000u)
                                                 + (u32)page * (vm_rd8(0x44C) | (u32)vm_rd8(0x44D) << 8));
            char row[133], line[3 * 132 + 2], t[32];
            for (y = 0; y < rows; y++) {
                u32 end = cols;
                while (end && ((u8)scr[y * cols + end - 1] == ' ' || !(u8)scr[y * cols + end - 1]))
                    end--;
                for (x = 0; x < end; x++)
                    row[x] = (u8)scr[y * cols + x] ? (char)scr[y * cols + x] : ' ';
                row[end] = 0;
                cp_to_utf8(cp, row, line, (int)sizeof line - 1);
                say(ch, 0, line);
                say(ch, 0, "\n");
            }
            ksnprintf(t, sizeof t, "cursor=%u,%u\n", vm_rd8(0x450 + page * 2u), vm_rd8(0x451 + page * 2u));
            say(ch, 0, t);
            ssh_chan_exit(ch, 0);
        }
    } else if (!strcmp(cmd, "glos shot") || !strcmp(cmd, "glos shot --raw")) {
        struct shot *sh = shot_piece() ? shot_new(cmd[9] != 0, wake_ssh) : 0;
        if (!sh || stream_add(ch, shot_turn, shot_drop, sh) != 0) {
            if (sh)
                shot_free(sh);
            say(ch, 1, sh ? "glos shot: busy\n" : "glos shot: no memory\n");
            ssh_chan_exit(ch, 1);
        }
    } else if (!strcmp(cmd, "glos rec") || !strncmp(cmd, "glos rec ", 9)) {
        rec_cmd(ch, cmd + 8);
    } else if (!strncmp(cmd, "glos key ", 9) || !strncmp(cmd, "glos type ", 10) || !strncmp(cmd, "glos mouse ", 11)) {
        input_cmd(ch, cmd);
    } else if (!strcmp(cmd, "glos log sync on") || !strcmp(cmd, "glos log sync off") || !strcmp(cmd, "glos log sync")) {
        /* glos log sync [on|off]: every log line to COM1 at once (kprintf_sync), for runs that may freeze the PC */
        if (cmd[13])
            kprintf_sync(cmd[15] == 'n');
        say(ch, 0, kprintf_synced() ? "log sync on\n" : "log sync off\n");
        ssh_chan_exit(ch, 0);
    } else if (!strcmp(cmd, "glos log --follow") || !strcmp(cmd, "glos stat --follow")) {
        u32 *st = kmalloc(sizeof *st);
        if (st)                                 /* the log's place, or the next line's time */
            *st = cmd[5] == 'l' ? (klog_pos() > 0x4000 ? klog_pos() - 0x4000 : 0) : timer_ticks();
        if (!st || stream_add(ch, cmd[5] == 'l' ? follow_turn : stat_turn, plain_drop, st) != 0) {
            if (st)
                kfree(st);
            say(ch, 1, "glos: busy\n");
            ssh_chan_exit(ch, 1);
        }
    } else if (!strcmp(cmd, "glos stat") || !strcmp(cmd, "glos net") || !strcmp(cmd, "glos mem")) {
        char *b = kmalloc(4096);
        u32 n = 0;
        if (!b) {
            say(ch, 1, "glos: no memory\n");
            ssh_chan_exit(ch, 1);
            return 0;
        }
        if (cmd[5] == 's') {
            n = stat_line(b, 4096);
        } else if (cmd[5] == 'n') {
            n = net_stat(b, 4096, 0);
        } else {                                /* glos mem: where the memory GLOS has is */
            n = (u32)ksnprintf(b, 4096, "memory total_kb=%u free_kb=%u\nkernel image_kb=%u heap_kb=%u heap_max_kb=%u\n",
                               pmm_total_frames() * 4, mm_avail_frames() * 4, kernel_bytes() / 1024, kheap_bytes() / 1024,
                               HEAP_MAX / 1024);       /* (free: what can be had, the disk cache's frames too) */
            n += (u32)ksnprintf(b + n, 4096 - n, "dpmi ");
            n += dpmi_stat(b + n, 4096 - n);
            n += (u32)ksnprintf(b + n, 4096 - n, "\ncache kb=%u\n", cache_kb());
            {
                u32 held, peak;

                mm_kmap_figures(&held, &peak);  /* (the kmap window: a slow leak shows here before it's full) */
                n += (u32)ksnprintf(b + n, 4096 - n, "kmap held=%u peak=%u of=1024\n", held, peak);
            }
        }
        ssh_chan_write(ch, 0, (const uint8_t *)b, n);
        kfree(b);
        ssh_chan_exit(ch, 0);
    } else if (!strcmp(cmd, "glos vga") || !strncmp(cmd, "glos vga ", 9)) {
        /* glos vga [cr|sr|ext|ar|misc INDEX VALUE] (a diagnostic, display modes M10 on bench A): the VGA's registers
           read (MISC, SR0-4, CR0-18h, AR10h-14h, Matrox's CRTCEXT0-5 at 3DEh/3DFh), or one written (hex). */
        const char *q = cmd + 8;
        char b[600];
        u32 n = 0, i, idx = 0, val = 0, k;
        char what[8];
        while (*q == ' ')
            q++;
        for (k = 0; k < sizeof what - 1 && q[k] && q[k] != ' '; k++)
            what[k] = q[k];
        what[k] = 0;
        q += k;
        if (what[0]) {
            while (*q == ' ')
                q++;
            for (; (*q >= '0' && *q <= '9') || (*q >= 'a' && *q <= 'f') || (*q >= 'A' && *q <= 'F'); q++)
                idx = idx * 16 + (u32)(*q <= '9' ? *q - '0' : (*q | 0x20) - 'a' + 10);
            while (*q == ' ')
                q++;
            for (; (*q >= '0' && *q <= '9') || (*q >= 'a' && *q <= 'f') || (*q >= 'A' && *q <= 'F'); q++)
                val = val * 16 + (u32)(*q <= '9' ? *q - '0' : (*q | 0x20) - 'a' + 10);
            if (!strcmp(what, "cr"))
                outb(0x3D4, (u8)idx), outb(0x3D5, (u8)val);
            else if (!strcmp(what, "sr"))
                outb(0x3C4, (u8)idx), outb(0x3C5, (u8)val);
            else if (!strcmp(what, "ext"))
                outb(0x3DE, (u8)idx), outb(0x3DF, (u8)val);
            else if (!strcmp(what, "ar"))
                (void)inb(0x3DA), outb(0x3C0, (u8)(idx | 0x20)), outb(0x3C0, (u8)val);
            else if (!strcmp(what, "misc"))
                outb(0x3C2, (u8)idx);
        }
        n += (u32)ksnprintf(b + n, sizeof b - n, "misc=%02x sr=", inb(0x3CC));
        for (i = 0; i < 5; i++)
            outb(0x3C4, (u8)i), n += (u32)ksnprintf(b + n, sizeof b - n, "%02x ", inb(0x3C5));
        n += (u32)ksnprintf(b + n, sizeof b - n, "\ncr=");
        for (i = 0; i < 0x19; i++)
            outb(0x3D4, (u8)i), n += (u32)ksnprintf(b + n, sizeof b - n, "%02x ", inb(0x3D5));
        n += (u32)ksnprintf(b + n, sizeof b - n, "\next=");
        for (i = 0; i < 6; i++)
            outb(0x3DE, (u8)i), n += (u32)ksnprintf(b + n, sizeof b - n, "%02x ", inb(0x3DF));
        n += (u32)ksnprintf(b + n, sizeof b - n, "\nar=");
        for (i = 0x10; i < 0x15; i++) {
            (void)inb(0x3DA);
            outb(0x3C0, (u8)(i | 0x20));
            n += (u32)ksnprintf(b + n, sizeof b - n, "%02x ", inb(0x3C1));
        }
        (void)inb(0x3DA);
        n += (u32)ksnprintf(b + n, sizeof b - n, "\n");
        ssh_chan_write(ch, 0, (const uint8_t *)b, n);
        ssh_chan_exit(ch, 0);
    } else if (!strcmp(cmd, "glos display") || !strncmp(cmd, "glos display ", 13)) {
        /* glos display [on [WxHxBITS] | off | card [WxHxBITS] | vram KB | hz]: the desktop's screen (gfx/display.c).
           The VM thread does it when the stub next asks: the answer says only that it was asked. vram: at most
           this much of a Matrox card's memory for the desktop's windows from now on (0: as much as there is).
           hz: the refresh the card makes, measured by its retraces ([display] refresh's proof, G2). */
        const char *q = cmd + 12;
        char b[256];
        int what = -1, w = 0, h = 0, bits = 0;
        while (*q == ' ')
            q++;
        if (!strncmp(q, "on", 2) && (q[2] == ' ' || !q[2]))
            what = DISPLAY_ON, q += 2;
        else if (!strncmp(q, "card", 4) && (q[4] == ' ' || !q[4]))
            what = DISPLAY_CARD, q += 4;
        else if (!strcmp(q, "off"))
            what = DISPLAY_OFF, q += 3;
        else if (!strcmp(q, "monitor") || !strcmp(q, "MONITOR") || !strcmp(q, "edid") || !strcmp(q, "EDID")) {
            char *t = kmalloc(8192);            /* (display modes M1: the monitor as GLOS read it, its EDID's bytes) */
            u32 n = t ? ((q[0] | 32) == 'm' ? display_monitor(t, 8192) : display_edid_text(t, 8192)) : 0;
            if (t && n)
                ssh_chan_write(ch, 0, (const uint8_t *)t, n);
            else
                say(ch, 1, "glos display: no EDID read (the desktop's mode not set yet, or the monitor said none)\n");
            kfree(t);
            ssh_chan_exit(ch, n ? 0 : 1);
            return 0;
        } else if (display_m5(ch, q)) {
            return 0;                           /* (modes, add, remove, reset: display modes M5) */
        } else if (!strcmp(q, "regs")) {      /* (a diagnostic: the own family's display registers) */
            char *t = kmalloc(4096);
            if (t) {
                say(ch, 0, own_regs(t, 4096) ? t : "display regs: none for this card\n");
                kfree(t);
            }
            ssh_chan_exit(ch, t ? 0 : 1);
            return 0;
        } else if (!strcmp(q, "hz")) {
            u32 hz = display_measure_hz();
            ksnprintf(b, sizeof b, "display hz=%u.%02u\n", hz / 100, hz % 100);
            say(ch, 0, b);
            ssh_chan_exit(ch, hz ? 0 : 1);
            return 0;
        } else if (!strncmp(q, "vram ", 5)) {
            int kb = -1;
            q += 5;
            if (number(&q, &kb) == 0 && !*q && kb >= 0) {
                display_vram_limit((u32)kb << 10);
                ssh_chan_exit(ch, 0);
                return 0;
            }
            what = -2;
        }
        while (*q == ' ')
            q++;
        if (what > DISPLAY_OFF && *q
            && (number(&q, &w) != 0 || *q++ != 'x' || number(&q, &h) != 0 || *q++ != 'x' || number(&q, &bits) != 0 || *q
                || w < 320 || w > 4096 || h < 200 || h > 4096 || (bits != 8 && bits != 16 && bits != 24 && bits != 32)))
            what = -2;
        if ((what < 0 && *q) || what == -2) {
            say(ch, 1, "glos display: usage: glos display [on [WxHxBITS] | card [WxHxBITS] | off | vram KB | hz | monitor"
                       " | edid | modes | add WxH[@HZ] [cvt|rb|rb2|gtf|dmt|native] | remove WxH[@HZ] | reset] (BITS 8,"
                       " 16 or 32)\n");
            ssh_chan_exit(ch, 2);
        } else if (what < 0) {
            /* (the lines are longer than b: the Control Panel's caps line, the engine's, the GPU's) */
            char *t = kmalloc(2048);
            if (t) {
                ssh_chan_write(ch, 0, (const uint8_t *)t, display_stat(t, 2048));
                kfree(t);
            }
            ssh_chan_exit(ch, t ? 0 : 1);
        } else if (display_ask(what, (u32)w, (u32)h, (u32)bits) != 0) {
            say(ch, 1, "glos display: busy\n");
            ssh_chan_exit(ch, 1);
        } else {
            ssh_chan_exit(ch, 0);
        }
    } else if (!strcmp(cmd, "glos config") || !strncmp(cmd, "glos config ", 12)) {
        config_cmd(ch, cmd + 11);
    } else if (!strcmp(cmd, "glos cache") || !strcmp(cmd, "glos cache drop") || !strcmp(cmd, "glos cache lbas")) {
        char *b = kmalloc(8192);                /* the disk cache (kernel/drv/cache.c): its numbers as a line of JSON; */
        u32 n;                                  /* drop: every block first (cold timings without a reboot); lbas: */
        if (!b) {                               /* count mode's sectors */
            say(ch, 1, "glos: no memory\n");
            ssh_chan_exit(ch, 1);
            return 0;
        }
        if (cmd[10] == ' ' && cmd[11] == 'd')
            cache_drop("command");
        n = cmd[10] == ' ' && cmd[11] == 'l' ? cache_lbas(b, 8192) : cache_stat(b, 8192);
        ssh_chan_write(ch, 0, (const uint8_t *)b, n);
        kfree(b);
        ssh_chan_exit(ch, 0);
    } else if (!strcmp(cmd, "glos kbc")) {    /* (bench H) the keyboard controller's last 64 events: what the
                                                   keyboard sent, where each byte went */
        char *b = kmalloc(4096);
        u32 n = b ? vkbc_trace_text(b, 4096) : 0;
        if (n)
            ssh_chan_write(ch, 0, (const uint8_t *)b, n);
        kfree(b);
        ssh_chan_exit(ch, n ? 0 : 1);
    } else if (!strcmp(cmd, "glos time")) {
        char b[400];
        clock_text(b, sizeof b);
        say(ch, 0, b);
        ssh_chan_exit(ch, 0);
    } else if (!strcmp(cmd, "glos time sync")) {
        struct tsync *t = kmalloc(sizeof *t);
        if (t) {
            t->sets = clock_sets();
            t->until = timer_ticks() + 30 * 1024;
        }
        if (!t || stream_add(ch, tsync_turn, plain_drop, t) != 0) {
            if (t)
                kfree(t);
            say(ch, 1, "glos: busy\n");
            ssh_chan_exit(ch, 1);
        } else {
            net_sntp_restart();
        }
    } else if (!strncmp(cmd, "glos time set ", 14)) {
        u32 t;
        char b[400];
        if (time_parse(cmd + 14, &t) != 0) {
            say(ch, 1, "glos time: YYYY-MM-DDTHH:MM:SS, with a Z for UTC\n");
            ssh_chan_exit(ch, 2);
        } else {
            clock_set(t, "hand");
            clock_text(b, sizeof b);
            say(ch, 0, b);
            ssh_chan_exit(ch, 0);
        }
    } else if (!strcmp(cmd, "glos pmc") || !strncmp(cmd, "glos pmc ", 9)) {
        /* glos pmc start EV0 [EV1] [os] | read | stop: the CPU's performance counters (kernel/arch/pmc.c; Intel's
           P6 family). An event in hexadecimal as unit mask and event number (UUEE). */
        const char *q = cmd + 8, *why = 0;
        u32 evs[2] = { 0, 0 }, nev = 0;
        int os = 0;
        char line[160];
        while (*q == ' ')
            q++;
        if (!strncmp(q, "start", 5) && (q[5] == ' ' || !q[5])) {
            q += 5;
            for (;;) {
                u32 v = 0, digits = 0;
                while (*q == ' ')
                    q++;
                if (!*q)
                    break;
                if (!strncmp(q, "os", 2) && (q[2] == ' ' || !q[2])) {
                    os = 1, q += 2;
                    continue;
                }
                for (; (*q >= '0' && *q <= '9') || ((*q | 0x20) >= 'a' && (*q | 0x20) <= 'f'); q++, digits++)
                    v = v << 4 | (u32)(*q <= '9' ? *q - '0' : (*q | 0x20) - 'a' + 10);
                if (!digits || digits > 4 || (*q && *q != ' ') || nev == 2) {
                    nev = 3;
                    break;
                }
                evs[nev++] = v;
            }
            if (nev < 1 || nev > 2)
                why = "usage";
            else
                why = pmc_start(vm.bi->cpuid_edx, evs[0], evs[1], os);
            if (!why)
                why = pmc_read(vm.bi->cpuid_edx, line, sizeof line);
        } else if (!strcmp(q, "read")) {
            why = pmc_read(vm.bi->cpuid_edx, line, sizeof line);
        } else if (!strcmp(q, "prof on") || !strcmp(q, "prof off")) {
            why = prof_ctl(vm.bi->cpuid_edx, q[6] == 'n');
            if (!why)
                ksnprintf(line, sizeof line, "GLOS-PROF %s\n", q[6] == 'n' ? "on" : "off");
        } else if (!strcmp(q, "prof")) {
            u32 at = 0;
            static char threads[1536];
            while (prof_dump(line, sizeof line, &at))
                say(ch, 0, line);
            sched_prof_dump(threads, sizeof threads);
            say(ch, 0, threads);
            line[0] = 0;
        } else if (!strcmp(q, "stop")) {
            why = pmc_stop(vm.bi->cpuid_edx);
            if (!why)
                ksnprintf(line, sizeof line, "GLOS-PMC stopped\n");
        } else {
            why = "usage";
        }
        if (why && !strcmp(why, "usage")) {
            say(ch, 1, "glos pmc: usage: glos pmc start EV0 [EV1] [os] | read | stop (events in hexadecimal: UUEE)\n");
            ssh_chan_exit(ch, 2);
        } else if (why) {
            say(ch, 1, "glos pmc: ");
            say(ch, 1, why);
            say(ch, 1, "\n");
            ssh_chan_exit(ch, 1);
        } else {
            say(ch, 0, line);
            ssh_chan_exit(ch, 0);
        }
    } else if (ci_starts(cmd, "glos testdisk ")) {
        /* glos testdisk attach PATH | detach | gone: a disk image as a disk that comes and goes (vdos.c), as a USB
           stick's driver attaches one: for loopa's cases (native GLOS's) */
        char t[256];
        int e = vdos_testdisk(cmd + 14, t, sizeof t);
        say(ch, e != 0, t);
        ssh_chan_exit(ch, e != 0);
    } else if ((ci_starts(cmd, "glos eject ") || ci_starts(cmd, "glos unmount ")) && strchr(cmd, ':')) {
        /* (U7) glos eject X: / glos unmount X:: a removable drive's device put away (vdos.c): its volumes written out
           and their letters freed, refused while a program has a file open there; eject then tells the device it may
           go, or opens a CD's tray. The shell's EJECT and UNMOUNT. */
        char t[160];
        int eject = ci_starts(cmd, "glos eject "), e;
        const char *p = cmd + (eject ? 11 : 13);
        while (*p == ' ')
            p++;
        e = (p[1] != ':' || p[2]) ? (ksnprintf(t, sizeof t, "%s X:\n", eject ? "EJECT" : "UNMOUNT"), -1)
            : vdos_disk_unmount((p[0] | 32) - 'a', eject, t, sizeof t);
        say(ch, e != 0, t);
        ssh_chan_exit(ch, e != 0);
    } else if (ci_starts(cmd, "glos mount") && (!cmd[10] || cmd[10] == ' ')) {
        /* (U7) glos mount: the removable disks, mounted or not; glos mount n: one unmounted mounted again. The shell's
           MOUNT. */
        char t[400];
        int e = vdos_disk_mount(cmd + 10, t, sizeof t);
        say(ch, e != 0, t);
        ssh_chan_exit(ch, e != 0);
    } else if (ci_starts(cmd, "glos cdrom") && (!cmd[10] || cmd[10] == ' ')) {
        /* glos cdrom: the CD drives (N4, native GLOS's own: kernel/drv/cdrom.c); glos cdrom mount PATH: an ISO 9660
           image, or a CUE sheet's data track, as a drive of its own (C7), the next letter; glos cdrom eject X:: an
           image taken away, or a drive's tray opened (not while a program has a file open there). */
        const char *p = cmd + 10;
        char t[512];
        int e = 0;
        while (*p == ' ')
            p++;
        if (!*p) {
            vdos_cd_list(t, sizeof t);
        } else if (ci_starts(p, "mount ") && p[6]) {
            e = vdos_cd_mount(p + 6, t, sizeof t) < 0;
        } else if (ci_starts(p, "eject ") && p[6] && p[7] == ':' && !p[8]) {
            int l = (p[6] | 32) - 'a';
            e = l < 0 || l > 25 || vdos_cd_eject(l, t, sizeof t) != 0;
            if (l < 0 || l > 25)
                ksnprintf(t, sizeof t, "glos cdrom eject X:\n");
        } else {
            ksnprintf(t, sizeof t, "glos cdrom [mount PATH | eject X:]\n");
            e = 2;
        }
        say(ch, e != 0, t);
        ssh_chan_exit(ch, e);
    } else if (ci_starts(cmd, "glos mtrr") && (!cmd[9] || cmd[9] == ' ')) {
        /* glos mtrr: the CPU's variable memory-type ranges. glos mtrr lfb on: the video card's linear framebuffer
           write-combining (its prefetchable memory, by PCI); glos mtrr wc BASE MB: a range named (hexadecimal
           base, megabytes); glos mtrr off: GLOS's range taken away. An experiment (the owner, 2026-11-14): what
           FASTVID does from plain DOS. Programs started afterwards have it; kernel/arch/mtrr.c.
           glos mtrr page BASE [KB]: 4 to 64 KB of a video card's own memory (by PCI) write-combining, for a card
           that takes its commands in bursts through a window of its registers (DOS-GL's Rage 128 layer,
           2026-11-21; a program asks for its own by DRAW's CACHE); glos mtrr page off. */
        const char *p = cmd + 9;
        char t[1024];
        u32 base = 0, bytes = 0;
        int e = -2, on = 1, page = 0;
        while (*p == ' ')
            p++;
        if (!*p) {
            mtrr_text(t, sizeof t);
            say(ch, 0, t);
            ssh_chan_exit(ch, 0);
        } else {
            if ((ci_starts(p, "vga on") && !p[6]) || (ci_starts(p, "vga off") && !p[7])) {
                e = mtrr_vga((p[5] | 32) == 'n');
                say(ch, e != 0, e ? "glos mtrr: this CPU has no fixed ranges to set\n"
                    : (p[5] | 32) == 'n' ? "Write-combining is on for the VGA's window (A0000h, 64 KB).\n"
                    : "The VGA's window is as it was found.\n");
                ssh_chan_exit(ch, e != 0);
                return 0;
            }
            if (ci_starts(p, "off") && !p[3]) {
                on = 0;
                page = 2;                       /* (both go) */
            } else if (ci_starts(p, "page off") && !p[8]) {
                on = 0;
                page = 1;
            } else if (ci_starts(p, "page ")) {
                u32 kb = 0;
                page = 1;
                for (p += 5; (*p >= '0' && *p <= '9') || ((*p | 32) >= 'a' && (*p | 32) <= 'f'); p++)
                    base = base << 4 | (u32)(*p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10);
                while (*p == ' ')
                    p++;
                if (!*p)
                    kb = 4;
                for (; *p >= '0' && *p <= '9' && kb < 4096; p++)
                    kb = kb * 10 + (u32)(*p - '0');
                bytes = *p || kb > 64 ? 0 : kb << 10;
                if (bytes && ((bytes & 0xFFF) || !pci_video_mem(base, bytes)))
                    bytes = 0;
            } else if (ci_starts(p, "lfb off") && !p[7]) {
                on = 0;
            } else if (ci_starts(p, "lfb on") && !p[6]) {
                bytes = pci_lfb_range(&base, 0);
            } else if (ci_starts(p, "wc ")) {
                u32 mb = 0;
                for (p += 3; (*p >= '0' && *p <= '9') || ((*p | 32) >= 'a' && (*p | 32) <= 'f'); p++)
                    base = base << 4 | (u32)(*p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10);
                while (*p == ' ')
                    p++;
                for (; *p >= '0' && *p <= '9' && mb < 4096; p++)
                    mb = mb * 10 + (u32)(*p - '0');
                bytes = *p || mb > 2048 ? 0 : mb << 20;
            } else {
                on = -1;
            }
            if (on < 0) {
                say(ch, 1, "glos mtrr [lfb on | lfb off | vga on | vga off | wc BASE MB | page BASE [KB] | page off | off]\n"
                    "(BASE hexadecimal; MB a power of two; KB 4, 8, 16, 32 or 64, in a video card's own memory)\n");
                ssh_chan_exit(ch, 2);
            } else {
                if (page == 2) {                /* (off: the framebuffer's range and the command's page) */
                    int e2 = mtrr_wc_page(0, 0, 0, 0);
                    e = mtrr_wc(0, 0, 0);
                    if (e2 == 0)
                        e = 0;
                } else if (page) {
                    e = on && !bytes ? -2 : mtrr_wc_page(0, base, bytes, on);
                } else {
                    e = on && !bytes ? -2 : mtrr_wc(base, bytes, on);
                }
                if (e == 0 && on && page)
                    ksnprintf(t, sizeof t, "Write-combining is on for the %u KB at %08x. Programs that map it from now on have it.\n",
                              bytes >> 10, base);
                else if (e == 0 && on)
                    ksnprintf(t, sizeof t, "Write-combining is on for %08x, %u MB. Programs started from now on have it.\n",
                              base, bytes >> 20);
                else
                    ksnprintf(t, sizeof t, "%s\n", e == 0 ? "Write-combining is off again."
                              : e == 1 ? "That memory is write-combining already (the BIOS set it): nothing changed."
                              : e == -1 ? "glos mtrr: this CPU has no write-combining to set (no MTRRs, or they are off)"
                              : e == -2 && page ? "glos mtrr: no such range (4 to 64 KB, a power of two, the base a multiple of it, all inside a video card's own memory by PCI)"
                              : e == -2 ? "glos mtrr: no such range (no video card's framebuffer found by PCI, or a base or size that won't do)"
                              : e == -3 ? "glos mtrr: the range meets one the BIOS set with another type: left alone (glos mtrr lists them)"
                              : e == -4 ? "glos mtrr: the CPU has no range left"
                              : e == -6 ? "glos mtrr: a program has a page of its own write-combining now"
                              : "glos mtrr: GLOS has set none");
                say(ch, e < 0, t);
                ssh_chan_exit(ch, e < 0);
            }
        }
    } else if (!strncmp(cmd, "glos pci latency ", 17)) {
        /* (2026-12-30, athlon64's disk stalls: the NIC's receive DMA beside the BIOS's SATA DMA through a VIA
           southbridge, DOS-GL's lead) glos pci latency BUS:DEV.FN [N]: that function's PCI latency timer (its
           configuration byte 0Dh, in PCI clocks) said, or set to N (0-255, logged): to find whether a bus master's
           shorter bursts let the other through. */
        const char *p = cmd + 17;
        u32 v[3] = { 0, 0, 0 }, k, lat = 0, has = 0, was;
        char t[96];
        for (k = 0; k < 3; k++) {
            u32 digits = 0;
            for (; (*p >= '0' && *p <= '9') || ((*p | 32) >= 'a' && (*p | 32) <= 'f'); p++, digits++)
                v[k] = v[k] * 16 + (u32)(*p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10);
            if (!digits || (k < 2 && *p++ != (k ? '.' : ':')))
                break;
        }
        if (k == 3 && *p == ' ') {
            for (p++; *p >= '0' && *p <= '9' && lat < 1000; p++)
                lat = lat * 10 + (u32)(*p - '0'), has = 1;
        }
        if (k < 3 || *p || v[0] > 255 || v[1] > 31 || v[2] > 7 || lat > 255
            || (pci_read32(v[0], v[1], v[2], 0) & 0xFFFF) == 0xFFFF) {
            say(ch, 1, "glos pci latency BUS:DEV.FN [N] (the function as glos pci lists it; N 0-255 PCI clocks)\n");
            ssh_chan_exit(ch, 2);
        } else {
            was = (pci_read32(v[0], v[1], v[2], 0x0C) >> 8) & 0xFF;
            if (has) {
                pci_write8(v[0], v[1], v[2], 0x0D, lat);
                kprintf("GLOS-PCI latency %02x:%02x.%u was=%u now=%u (glos pci latency)\n", v[0], v[1], v[2], was,
                        (pci_read32(v[0], v[1], v[2], 0x0C) >> 8) & 0xFF);
            }
            ksnprintf(t, sizeof t, "pci %02x:%02x.%u latency=%u%s\n", v[0], v[1], v[2],
                      (pci_read32(v[0], v[1], v[2], 0x0C) >> 8) & 0xFF, has ? "" : " (glos pci latency ... N: set)");
            say(ch, 0, t);
            ssh_chan_exit(ch, 0);
        }
    } else if (!strncmp(cmd, "glos pci ", 9)) {
        /* glos pci BUS:DEV.FN: that function's configuration space, its 256 bytes as they read now. */
        const char *p = cmd + 9;
        u32 v[3] = { 0, 0, 0 }, k, r;
        char t[80];
        for (k = 0; k < 3; k++) {
            u32 digits = 0;
            for (; (*p >= '0' && *p <= '9') || ((*p | 32) >= 'a' && (*p | 32) <= 'f'); p++, digits++)
                v[k] = v[k] * 16 + (u32)(*p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10);
            if (!digits || (k < 2 && *p++ != (k ? '.' : ':')))
                break;
        }
        if (k < 3 || *p || v[0] > 255 || v[1] > 31 || v[2] > 7) {
            say(ch, 1, "glos pci [BUS:DEV.FN] (hexadecimal, as glos pci lists them)\n");
            ssh_chan_exit(ch, 2);
        } else {
            for (r = 0; r < 256; r += 16) {
                ksnprintf(t, sizeof t, "%02x: %08x %08x %08x %08x\n", r, pci_read32(v[0], v[1], v[2], r),
                          pci_read32(v[0], v[1], v[2], r + 4), pci_read32(v[0], v[1], v[2], r + 8),
                          pci_read32(v[0], v[1], v[2], r + 12));
                say(ch, 0, t);
            }
            ssh_chan_exit(ch, 0);
        }
    } else if (!strcmp(cmd, "glos sata")) {
        /* (2027-01-01, athlon64's SSD stalls, all within ~15 minutes of a power-up: whether its link had gone to a
           power state the controller couldn't wake it from) A VIA VT6420-family SATA controller's (the VT8237A's
           1106:0591, 3149, 5337, 5372, 7372: Linux's vt6420 type) own link registers, read only: per port at BAR 5
           + port * 80h, SStatus (+0: DET the link, SPD its speed, IPM active, partial or slumber), SError (+4) and
           SControl (+8: IPM's bits forbid partial and slumber; Linux writes 300h, both forbidden, as it loads). Said
           for a baseline and at a stall, never written. */
        static const u16 ids[] = { 0x0591, 0x3149, 0x5337, 0x5372, 0x7372 };
        static const char *const ipm[] = { "none", "active", "partial", "?", "?", "?", "slumber" };
        struct pci_dev *d;
        char t[160];
        int i, k, port, said = 0;
        for (i = 0; (d = pci_at(i)) != NULL; i++) {
            if (d->vendor != 0x1106)
                continue;
            for (k = 0; k < (int)(sizeof ids / sizeof ids[0]) && ids[k] != d->device; k++) ;
            if (k == (int)(sizeof ids / sizeof ids[0]) || !(d->bar[5] & 1) || !(d->bar[5] & ~3u))
                continue;
            for (port = 0; port < 2; port++) {
                u16 b = (u16)((d->bar[5] & ~3u) + (u32)port * 0x80u);
                u32 st = inl(b), er = inl((u16)(b + 4)), ct = inl((u16)(b + 8));
                ksnprintf(t, sizeof t, "sata %02x:%02x.%u %04x:%04x port=%d sstatus=%03x (det=%u spd=%u ipm=%s) "
                          "serror=%08x scontrol=%03x (ipm=%u: %s)\n", d->bus, d->dev, d->fn, d->vendor, d->device, port,
                          st & 0xFFF, st & 0xF, st >> 4 & 0xF, (st >> 8 & 0xF) < 7 ? ipm[st >> 8 & 0xF] : "?", er,
                          ct & 0xFFF, ct >> 8 & 0xF, (ct >> 8 & 3) == 3 ? "partial and slumber forbidden"
                          : (ct >> 8 & 3) == 0 ? "partial and slumber allowed" : (ct >> 8 & 1) ? "partial forbidden"
                          : "slumber forbidden");
                say(ch, 0, t);
                said++;
            }
        }
        if (!said)
            say(ch, 0, "sata: no VIA VT6420-family SATA controller with its BAR 5 here\n");
        ssh_chan_exit(ch, 0);
    } else if (!strcmp(cmd, "glos pci")) {
        /* The PC's PCI functions as GLOS found them: where each is, what it is, its interrupt line, its first
           memory and I/O ranges, and who keeps it (docs/devices.md). For a card GLOS has no driver for yet. */
        static const char *const keeper[] = { "dos", "glos", "quiet" };
        const struct pci_dev *d;
        char t[160];
        int i, k;
        for (i = 0; (d = pci_at(i)) != 0; i++) {
            u32 n = (u32)ksnprintf(t, sizeof t, "%02x:%02x.%u %04x:%04x class=%02x%02x%02x rev=%02x irq=%u pin=%u keeper=%s",
                                   d->bus, d->dev, d->fn, d->vendor, d->device, d->class, d->subclass, d->progif,
                                   pci_read32(d->bus, d->dev, d->fn, 8) & 0xFF, d->irq == 0xFF ? 0 : d->irq, d->pin,
                                   keeper[d->keeper < 3 ? d->keeper : 0]);
            for (k = 0; k < 6 && n + 24 < sizeof t; k++)
                if (d->bar[k])
                    n += (u32)ksnprintf(t + n, sizeof t - n, d->bar[k] & 1 ? " io%d=%04x" : " mem%d=%08x", k,
                                        d->bar[k] & (d->bar[k] & 1 ? ~3u : ~15u));
            ksnprintf(t + n, sizeof t - n, "\n");
            say(ch, 0, t);
        }
        if (!i)
            say(ch, 0, "no PCI\n");
        ssh_chan_exit(ch, 0);
    } else if (ci_starts(cmd, "glos net server ") || ci_starts(cmd, "glos net client ")
               || (ci_starts(cmd, "glos net cable off") && !cmd[18])) {
        /* the cable link (docs/cable.md): glos net server|client COMn [BAUD], glos net cable off */
        const char *p = cmd + 16;
        u32 role = (cmd[9] | 32) == 's' ? BI_CABLE_SERVER : (cmd[10] | 32) == 'l' ? BI_CABLE_CLIENT : 0, com = 0;
        int baud = 0, e = -5;
        if (!role)
            e = net_cable(0, 0, 0);
        else if ((p[0] | 32) == 'l' && (p[1] | 32) == 'p' && (p[2] | 32) == 't' && p[3] >= '1' && p[3] <= '3' && !p[4])
            e = net_cable(role, 16u + (u32)(p[3] - '0'), 0);    /* a parallel (LapLink) cable: PLIP */
        else if ((p[0] | 32) == 'c' && (p[1] | 32) == 'o' && (p[2] | 32) == 'm' && p[3] >= '1' && p[3] <= '4'
                 && (!p[4] || p[4] == ' ')) {
            com = (u32)(p[3] - '0');
            p += 4;
            while (*p == ' ')
                p++;
            if (!*p || (number(&p, &baud) == 0 && !*p && baud > 0))
                e = baud > 115200 || (baud && 115200 % baud) ? -3 : net_cable(role, com, (u32)baud);  /* (a speed
                                                   that can't be set leaves a link that is up as it is) */
        }
        if (e == 0) {
            char t[400];
            u32 n = (u32)ksnprintf(t, sizeof t, role ? "" : "The cable link is off.\n");
            if (role)
                n = slip_stat(t, sizeof t);
            ssh_chan_write(ch, 0, (const uint8_t *)t, n);
            ssh_chan_exit(ch, 0);
        } else {
            say(ch, 1, e == -5 ? "glos net: server|client COMn [BAUD] | server|client LPTn | cable off (COM1 to COM4, 115200 unless "
                                 "said; LPT1 to LPT3, a LapLink cable)\n"
                : e == -1 ? "glos net: no port answers there\n"
                : e == -3 ? "glos net: the speed is 115200 divided by a whole number (57600, 38400, 19200, 9600 ...)\n"
                : e == -4 ? "glos net: no network thread runs (GLOS.CFG: [net] cable = server COM1, then restart GLOS)\n"
                : "glos net: the cable link could not be started\n");
            ssh_chan_exit(ch, e == -5 ? 2 : 1);
        }
    } else if (!strcmp(cmd, "glos arp") || !strncmp(cmd, "glos arp ", 9)) {
        arp_cmd(ch, cmd[8] ? cmd + 9 : "");
    } else if (!strcmp(cmd, "glos netstat") || !strncmp(cmd, "glos netstat ", 13)) {
        netstat_cmd(ch, cmd[12] ? cmd + 13 : "");
    } else if (!strcmp(cmd, "glos ss") || !strncmp(cmd, "glos ss ", 8)) {
        ss_cmd(ch, cmd[7] ? cmd + 8 : "");
    } else if (!strcmp(cmd, "glos nc") || !strncmp(cmd, "glos nc ", 8)) {
        nc_cmd(ch, cmd[7] ? cmd + 8 : "");
    } else if (!strcmp(cmd, "glos route") || !strncmp(cmd, "glos route ", 11)) {
        route_cmd(ch, cmd[10] ? cmd + 11 : "");
    } else if (!strcmp(cmd, "glos nslookup") || !strncmp(cmd, "glos nslookup ", 14)) {
        dnsq_cmd(ch, DQ_NSLOOKUP, cmd[13] ? cmd + 14 : "");
    } else if (!strcmp(cmd, "glos host") || !strncmp(cmd, "glos host ", 10)) {
        dnsq_cmd(ch, DQ_HOST, cmd[9] ? cmd + 10 : "");
    } else if (!strcmp(cmd, "glos dig") || !strncmp(cmd, "glos dig ", 9)) {
        dnsq_cmd(ch, DQ_DIG, cmd[8] ? cmd + 9 : "");
    } else if (!strcmp(cmd, "glos defrag") || !strncmp(cmd, "glos defrag ", 12)) {
        defrag_cmd(ch, cmd[11] ? cmd + 12 : "");
    } else if (!strcmp(cmd, "glos ping") || !strncmp(cmd, "glos ping ", 10)) {
        ping_cmd(ch, PG_PING, cmd[9] ? cmd + 10 : "");
    } else if (!strcmp(cmd, "glos tracert") || !strncmp(cmd, "glos tracert ", 13)) {
        ping_cmd(ch, PG_TRACERT, cmd[12] ? cmd + 13 : "");
    } else if (!strcmp(cmd, "glos traceroute") || !strncmp(cmd, "glos traceroute ", 16)) {
        ping_cmd(ch, PG_TRACEROUTE, cmd[15] ? cmd + 16 : "");
    } else if (!strcmp(cmd, "glos ipconfig") || !strncmp(cmd, "glos ipconfig ", 14)) {
        ipconfig_cmd(ch, cmd[13] ? cmd + 14 : "");
    } else if (!strcmp(cmd, "glos ip") || !strncmp(cmd, "glos ip ", 8)) {
        ip_cmd(ch, cmd[7] ? cmd + 8 : "");
    } else if (!strcmp(cmd, "glos ifconfig") || !strncmp(cmd, "glos ifconfig ", 14)) {
        net_show(ch, 3, 0);
    } else if (!strcmp(cmd, "glos hostname") || !strncmp(cmd, "glos hostname ", 14)) {
        hostname_cmd(ch, cmd[13] ? cmd + 14 : "");
    } else if (!strncmp(cmd, "glos net resolve ", 17)) {
        struct resolve *r = kmalloc(sizeof *r);
        if (r) {
            r->look = net_lookup_start(cmd + 17);
            r->until = timer_ticks() + 10 * 1024;
        }
        if (!r || r->look < 0 || stream_add(ch, resolve_turn, plain_drop, r) != 0) {
            if (r && r->look >= 0)
                net_lookup_drop(r->look);
            if (r)
                kfree(r);
            say(ch, 1, "glos net: busy, or no network\n");
            ssh_chan_exit(ch, 1);
        }
    } else if (!strcmp(cmd, "glos clip") || !strncmp(cmd, "glos clip ", 10)) {
        /* glos clip [TEXT]: the clipboard's text shown (its first 28 KB), or set (\n, \t, \\ as glos type has
           them) (M9) */
        char *b = kmalloc(0x7000);
        if (!b) {
            say(ch, 1, "glos: no memory\n");
            ssh_chan_exit(ch, 1);
        } else if (cmd[9]) {
            const char *p = cmd + 10;
            u32 n = 0;
            for (; *p && n < 0x7000; p++) {
                char c = *p;
                if (c == '\\' && p[1]) {
                    p++;
                    c = *p == 'n' ? '\n' : *p == 't' ? '\t' : *p == 'r' ? '\r' : *p;
                }
                b[n++] = c;
            }
            ssh_chan_exit(ch, clip_set(b, n) == 0 ? 0 : 1);
            kfree(b);
        } else {
            u32 n = clip_get(b, 0x7000);
            ssh_chan_write(ch, 0, (const uint8_t *)b, n < 0x7000 ? n : 0x7000);
            kfree(b);
            ssh_chan_exit(ch, 0);
        }
    } else if (!strcmp(cmd, "glos idle") || !strncmp(cmd, "glos idle ", 10)) {
        /* The idle time, the saver and the screen's power (kernel/wm/idle.c). For tests: "+SECONDS" as if nobody
           had touched anything for so long more; "saver" and "wake" start and end the saver now. */
        char b[120];
        const char *arg = cmd[9] ? cmd + 10 : "";
        int bad = 0;
        if (arg[0] == '+') {
            u32 n = 0;
            for (arg++; *arg >= '0' && *arg <= '9'; arg++)
                n = n * 10 + (u32)(*arg - '0');
            idle_pretend(n);
        } else if (!strcmp(arg, "saver") || !strcmp(arg, "wake")) {
            if (idle_saver_ask(arg[0] == 's') != 0) {
                say(ch, 1, "glos idle: no desktop on the screen\n");
                bad = 1;
            }
        } else if (arg[0]) {
            say(ch, 1, "glos idle: usage: glos idle [+SECONDS | saver | wake]\n");
            bad = 2;
        }
        if (!bad) {
            idle_stat(b, sizeof b);
            say(ch, 0, b);
        }
        ssh_chan_exit(ch, (u32)bad);
    } else if (!strcmp(cmd, "glos joy") || !strncmp(cmd, "glos joy ", 9)) {
        /* glos joy [a=X,Y|none] [b=X,Y|none] [buttons=NNNN] | off: the virtual game port's source, and its state
           (kernel/vm/vjoy.c, docs/gamepad.md) */
        char b[320], why[120];
        if (cmd[8] && joy_command(cmd + 9, why, sizeof why) != 0) {
            ksnprintf(b, sizeof b, "glos joy: %s\n", why);
            say(ch, 1, b);
            ssh_chan_exit(ch, 2);
        } else {
            ssh_chan_write(ch, 0, (const uint8_t *)b, (u32)joy_stat(b, sizeof b));
            ssh_chan_exit(ch, 0);
        }
    } else if (!strcmp(cmd, "glos pnp")) {
        /* glos pnp: the ISA Plug and Play cards, found again and listed (kernel/drv/pnpbus.c; phase H) */
        static char b[4096];
        ssh_chan_write(ch, 0, (const uint8_t *)b, pnpbus_stat(b, sizeof b));
        ssh_chan_exit(ch, 0);
    } else if (!strncmp(cmd, "glos usb line ", 14)) {
        /* glos usb line N BAUD MS [TEXT]: a test of a USB serial adapter's line USBn (U9, kernel/drv/usbline.c):
           opened at BAUD (8N1, no flow), TEXT sent, what comes in for MS read, closed; the result's line */
        char b[700];
        const char *p = cmd + 14;
        u32 v[3] = { 0, 0, 0 }, k;
        for (k = 0; k < 3; k++) {
            while (*p == ' ')
                p++;
            for (; *p >= '0' && *p <= '9'; p++)
                v[k] = v[k] * 10u + (u32)(*p - '0');
        }
        while (*p == ' ')
            p++;
        if (usb_line_test(v[0], v[1], p, v[2] > 30000 ? 30000 : v[2], b, sizeof b) != 0) {
            say(ch, 1, b);
            ssh_chan_exit(ch, 1);
        } else {
            ssh_chan_write(ch, 0, (const uint8_t *)b, (u32)strlen(b));
            ssh_chan_exit(ch, 0);
        }
    } else if (!strcmp(cmd, "glos console") || !strncmp(cmd, "glos console ", 13)) {
        /* glos console [COMn|off]: GLOS's shell as a plain terminal on a COM port, 115,200 8N1 (kernel/shell/scon.c:
           the native rescue's serial console, which a safe start puts on COM1), or no more; alone, where it is */
        const char *a = cmd + 12;
        char b[120];
        int r = 0;
        while (*a == ' ')
            a++;
        if ((a[0] | 32) == 'c' && (a[1] | 32) == 'o' && (a[2] | 32) == 'm' && a[3] >= '1' && a[3] <= '4' && !a[4])
            r = scon_start((u32)(a[3] - '0'));
        else if ((a[0] | 32) == 'o' && (a[1] | 32) == 'f' && (a[2] | 32) == 'f' && !a[3])
            scon_stop();
        else if (*a)
            r = -9;
        if (r == -9)
            ksnprintf(b, sizeof b, "glos console: usage: glos console [COM1-COM4|off]\n");
        else if (r != 0)
            ksnprintf(b, sizeof b, "glos console: COM%c %s\n", a[3],
                      r == -1 ? "isn't there" : r == -2 ? "is in use (or a console is on already)" : "couldn't be had");
        else if (scon_com())
            ksnprintf(b, sizeof b, "console COM%u 115200 8N1\n", scon_com());
        else
            ksnprintf(b, sizeof b, "console none\n");
        say(ch, r != 0, b);
        ssh_chan_exit(ch, r == -9 ? 2 : r != 0);
    } else if (!strncmp(cmd, "glos kernel ", 12)) {
        /* glos kernel try NAME [OPTION]: NAME in GLOS's folder at the next start, once (BOOTNEXT); glos kernel keep
           NAME: NAME the usual GLOSK.BIN, the one before kept as GLOSK.PRV (kernel/core/starts.c) */
        char w[3][16], why[120], b[160];
        const char *p = cmd + 12;
        u32 nw = 0, k;
        int r;
        memset(w, 0, sizeof w);
        while (*p && nw < 3) {
            while (*p == ' ')
                p++;
            for (k = 0; *p && *p != ' ' && k < sizeof w[0] - 1; p++)
                w[nw][k++] = *p;
            if (k)
                nw++;
        }
        why[0] = 0;
        if (nw >= 2 && !strcmp(w[0], "try"))
            r = kernel_try(w[1], nw == 3 ? w[2] : "", why, sizeof why);
        else if (nw == 2 && !strcmp(w[0], "keep"))
            r = kernel_keep(w[1], why, sizeof why);
        else
            r = -2, ksnprintf(why, sizeof why, "usage: glos kernel try NAME [normal|safe|safe-text|text|verbose] | keep NAME");
        if (r == 0)
            ksnprintf(b, sizeof b, w[0][0] == 't' ? "kernel: %s at the next start, once (BOOTNEXT); glos reboot starts it\n"
                                               : "kernel: %s is GLOSK.BIN now; the one before is GLOSK.PRV\n", w[1]);
        else
            ksnprintf(b, sizeof b, "glos kernel: %s\n", why);
        say(ch, r != 0, b);
        ssh_chan_exit(ch, r == -2 ? 2 : r != 0);
    } else if (!strcmp(cmd, "glos boot") || !strcmp(cmd, "glos boot usual")) {
        /* glos boot: this start's kernel (the usual GLOSK.BIN, or another: BOOTNEXT's once, or GLOSK.PRV after two
           starts that never came up), the start count, the previous kernel; glos boot usual: the count set to 0, the
           next start the usual kernel's (kernel/core/starts.c, the native rescue) */
        char b[160];
        int r = cmd[9] ? starts_usual() : 0;
        if (r != 0)
            say(ch, 1, "glos boot: no start count to set (not a native start, or its first two minutes)\n");
        else
            say(ch, 0, (starts_stat(b, sizeof b), b));
        ssh_chan_exit(ch, r != 0);
    } else if (!strcmp(cmd, "glos cpu") || !strcmp(cmd, "glos cpu rerate")) {
        /* glos cpu: the CPU and its rating (kernel/core/cpurate.c: DOS-GL's CPURATE, 100 the owner's Ryzen 9);
           glos cpu rerate: measured again now (a job in the system VM, a second or so) */
        struct cpu_rating c;
        char b[200];
        if (cmd[8]) {
            cpurate_rerate();
            say(ch, 0, "cpu: measuring again; `glos cpu` has it in a few seconds\n");
        } else {
            cpurate_get(&c);
            ksnprintf(b, sizeof b, "cpu \"%s\" signature=%08x mhz=%u rating=%u ref=%s measured=%u\n", c.name,
                      c.signature, c.mhz, c.rating, c.ref[0] ? c.ref : "-", c.time);
            say(ch, 0, b);
        }
        ssh_chan_exit(ch, 0);
    } else if (!strcmp(cmd, "glos temp")) {
        /* glos temp: the CPU's and the board's temperatures, read now, a line a sensor saying where from; "none"
           and why when nothing can be read (kernel/drv/hwmon.c: CPU power management's first step) */
        char *b = kmalloc(1024);
        if (b)
            ssh_chan_write(ch, 0, (const uint8_t *)b, hwmon_text(b, 1024));
        else
            say(ch, 1, "glos temp: no memory\n");
        kfree(b);
        ssh_chan_exit(ch, b ? 0 : 1);
    } else if (!strcmp(cmd, "glos power")) {
        /* glos power: the CPU's idle states (HLT, MWAIT, C1E, the TSC) and ACPI's tables (the PM timer, C2 and C3,
           \_S5), read-only (kernel/drv/power.c: CPU power management's survey before C1E and ACPI) */
        char *b = kmalloc(2048);
        if (b)
            ssh_chan_write(ch, 0, (const uint8_t *)b, power_text(b, 2048));
        else
            say(ch, 1, "glos power: no memory\n");
        kfree(b);
        ssh_chan_exit(ch, b ? 0 : 1);
    } else if (!strcmp(cmd, "glos usb")) {
        /* glos usb: GLOS's USB controllers and the devices on them (kernel/drv/uhci.c, docs/gamepad.md) */
        char b[1024];
        ssh_chan_write(ch, 0, (const uint8_t *)b, (u32)usb_stat(b, sizeof b));
        ssh_chan_exit(ch, 0);
    } else if (!strcmp(cmd, "glos secrets") || !strncmp(cmd, "glos secrets ", 13)) {
        /* glos secrets: the store's state. glos secrets unlock PASSWORD: opened for this run. glos secrets
           password OLD NEW: the master password set, changed or taken away (- for none). glos secrets allow|deny
           PROGRAM NAME: a program may use a shared secret, or no more. */
        char b[200], w[4][64];
        const char *p = cmd + 12;
        u32 nw = 0, k;
        int r = 0;
        memset(w, 0, sizeof w);
        while (*p && nw < 4) {
            while (*p == ' ')
                p++;
            for (k = 0; *p && *p != ' ' && k < 63; k++)
                w[nw][k] = *p++;
            if (k)
                nw++;
        }
        if (nw == 2 && !strcmp(w[0], "unlock"))
            r = secrets_unlock(w[1]);
        else if (nw == 3 && !strcmp(w[0], "password"))
            r = secrets_password(strcmp(w[1], "-") ? w[1] : "", strcmp(w[2], "-") ? w[2] : "");
        else if (nw == 3 && (!strcmp(w[0], "allow") || !strcmp(w[0], "deny")))
            r = secrets_grant(w[1], w[2], w[0][0] == 'a');
        else if (nw)
            r = 1;
        memset(w, 0, sizeof w);
        if (r == 1)
            k = (u32)ksnprintf(b, sizeof b, "glos secrets [unlock PASSWORD | password OLD NEW | allow PROGRAM NAME | deny PROGRAM NAME]\n");
        else if (r)
            k = (u32)ksnprintf(b, sizeof b, "glos secrets: %s\n", r == SEC_E_WRONG ? "wrong password" : r == SEC_E_LOCKED ? "locked"
                               : r == SEC_E_NONE ? "nothing to do" : "refused");
        else
            k = secrets_stat(b, sizeof b);
        ssh_chan_write(ch, 0, (const uint8_t *)b, k);
        ssh_chan_exit(ch, r ? 1 : 0);
    } else if (!strcmp(cmd, "glos devices")) {
        /* glos devices: every device GLOS found and what serves it, its details under it (kernel/drv/devlist.c
           says how the lines are written; the Control Panel's Devices page reads the same). */
        char *b = kmalloc(12288);
        u32 k = b ? dev_list(b, 12288) : 0;
        if (b)
            ssh_chan_write(ch, 0, (const uint8_t *)b, k);
        else
            say(ch, 1, "glos devices: no memory\n");
        kfree(b);
        ssh_chan_exit(ch, b ? 0 : 1);
    } else if (!strcmp(cmd, "glos services") || !strncmp(cmd, "glos services ", 14)) {
        /* glos services: the background apps ([services] run; kernel/core/services.c). glos services stop NAME:
           one ended, and left so; glos services start NAME: started again. */
        char b[1024];
        const char *p = cmd + 13;
        int what = 0, r = 0;
        u32 k;
        while (*p == ' ')
            p++;
        /* (The words in capitals too: the shell's SERVICES STOP NAME, typed as DOS's commands are.) */
        if ((p[0] | 0x20) == 's' && (p[1] | 0x20) == 't' && (p[2] | 0x20) == 'o' && (p[3] | 0x20) == 'p' && p[4] == ' ')
            what = 1, p += 5;
        else if ((p[0] | 0x20) == 's' && (p[1] | 0x20) == 't' && (p[2] | 0x20) == 'a' && (p[3] | 0x20) == 'r'
                 && (p[4] | 0x20) == 't' && p[5] == ' ')
            what = 2, p += 6;
        else if (*p)
            r = 1;
        while (*p == ' ')
            p++;
        if (what && services_ask(p, what) != 0)
            r = 2;
        if (r == 1)
            k = (u32)ksnprintf(b, sizeof b, "glos services [stop NAME | start NAME]\n");
        else if (r == 2)
            k = (u32)ksnprintf(b, sizeof b, "glos services: no such service\n");
        else
            k = what ? 0 : services_stat(b, sizeof b);
        ssh_chan_write(ch, 0, (const uint8_t *)b, k);
        ssh_chan_exit(ch, r ? 1 : 0);
    } else if (!strcmp(cmd, "glos audio")) {
        /* glos audio: the mixer and its streams (M8) */
        char b[512];
        ssh_chan_write(ch, 0, (const uint8_t *)b, mixer_stat(b, sizeof b));
        ssh_chan_exit(ch, 0);
    } else if (!strcmp(cmd, "glos desk") || !strcmp(cmd, "glos desk demo") || !strcmp(cmd, "glos desk clear")) {
        /* glos desk [demo | clear]: the desktop's windows; the demonstration's put up, or taken down */
        if (cmd[9]) {
            if (desk_demo(cmd[10] == 'd') != 0) {
                say(ch, 1, "glos desk: no memory\n");
                ssh_chan_exit(ch, 1);
            } else {
                ssh_chan_exit(ch, 0);
            }
        } else {
            char *b = kmalloc(2048);
            if (b)
                ssh_chan_write(ch, 0, (const uint8_t *)b, desk_stat(b, 2048));
            if (b)
                kfree(b);
            ssh_chan_exit(ch, b ? 0 : 1);
        }
    } else if (!strcmp(cmd, "glos kmod")) {
        /* glos kmod (2026-12-16): the loadable drivers' pack, the drivers linked, the last refusals (kmod.c) */
        char *b = kmalloc(2048);
        if (b)
            ssh_chan_write(ch, 0, (const uint8_t *)b, kmod_stat(b, 2048));
        kfree(b);
        ssh_chan_exit(ch, b ? 0 : 1);
    } else if (!strcmp(cmd, "glos shlib linger") || !strncmp(cmd, "glos shlib linger ", 18)) {
        /* glos shlib linger [N] (2026-12-15): a shared library's copy kept N seconds after its last user (30; 0 freed
           at once; at most 3600), for this start of GLOS (dpmi/shlib.c) */
        const char *q = cmd + 17;
        int n = 0, bad = 0;
        char t[48];
        if (*q == ' ') {
            q++;
            if (number(&q, &n) != 0 || *q || n < 0 || n > 3600)
                bad = 1;
            else
                shlib_linger_set((u32)n);
        }
        if (bad) {
            say(ch, 1, "glos shlib linger: N is 0 to 3600 seconds\n");
        } else {
            ksnprintf(t, sizeof t, "shlib linger=%u\n", shlib_linger());
            say(ch, 0, t);
        }
        ssh_chan_exit(ch, bad);
    } else if (!strcmp(cmd, "glos desk bench") || !strncmp(cmd, "glos desk bench ", 16)) {
        /* glos desk bench [N] (2026-12-13): the whole desktop drawn N times (20) with effects off and on, timed */
        const char *q = cmd + 15;
        int n = 20, r;
        struct desk_bench b;
        if (*q == ' ') {
            q++;
            if (number(&q, &n) != 0 || *q)
                n = -1;
        }
        r = desk_bench(n, &b);
        if (r == -1) {
            say(ch, 1, "glos desk bench: N is 1 to 1000\n");
        } else if (r) {
            say(ch, 1, "glos desk bench: the screen isn't the desktop's now\n");
        } else {
            char t[200];
            u32 k = (u32)ksnprintf(t, sizeof t, "desk bench %dx%dx%d frames=%d off=%u.%03ums on=%u.%03ums (+%d%%) "
                                   "rating=%d effects=%s shown=%s\n", b.w, b.h, b.bpp, b.frames,
                                   b.us[0] / 1000, b.us[0] % 1000, b.us[1] / 1000, b.us[1] % 1000,
                                   b.us[0] ? ((int)b.us[1] - (int)b.us[0]) * 100 / (int)b.us[0] : 0, b.rating,
                                   b.mode == 1 ? "on" : b.mode == 2 ? "off" : "auto", b.effects ? "on" : "off");
            ssh_chan_write(ch, 0, (const uint8_t *)t, k);
        }
        ssh_chan_exit(ch, r ? 1 : 0);
    } else if (!strncmp(cmd, "glos kill ", 10)) {
        const char *q = cmd + 10;
        int seq;
        if (number(&q, &seq) != 0 || *q || agent_kill_seq((u32)seq) != 0) {
            say(ch, 1, "glos kill: no such job (glos ps lists them)\n");
            ssh_chan_exit(ch, 1);
        } else {
            ssh_chan_exit(ch, 0);
        }
    } else if (!strcmp(cmd, "glos disk") || !strncmp(cmd, "glos disk ", 10) || !strcmp(cmd, "glos dd")
               || !strncmp(cmd, "glos dd ", 8)) {
        int dd = cmd[6] == 'd';
        static struct diskcmd_from from;        /* (S5) a shell's ask: its COMMAND.COM makes the calls (a program's
                                                   /C, SETUP.EXE's), and INSTALL takes the keys SETUP gave it */
        struct shsess *as = ask_session_of(ch, 0);
        struct diskcmd *d;
        memset(&from, 0, sizeof from);
        if (as) {
            from.via = shsess_dos_via(as, &from.xfer, &from.gone);
            (void)shsess_cmd_env(as, "GLOS_SETUP_PASSWD", from.passwd, sizeof from.passwd);
            (void)shsess_cmd_env(as, "GLOS_SETUP_SEED", from.seed, sizeof from.seed);
        }
        d = diskcmd_start(dd ? cmd[7] ? cmd + 8 : "" : cmd[9] ? cmd + 10 : "", wake_ssh, dd, as ? &from : 0);
        memset(&from, 0, sizeof from);
        if (!d || stream_add(ch, disk_turn, disk_drop, d) != 0) {
            if (d)
                diskcmd_free(d);
            say(ch, 1, "glos disk: another DISK or DD command is under way\n");
            ssh_chan_exit(ch, 1);
        }
    } else if (!strcmp(cmd, "glos ndos") || !strncmp(cmd, "glos ndos ", 10)) {
        struct ndcmd *nc = ndcmd_start(cmd[9] ? cmd + 10 : "", wake_ssh);
        if (!nc || stream_add(ch, ndos_turn, ndos_drop, nc) != 0) {
            if (nc)
                ndcmd_free(nc);
            say(ch, 1, "glos ndos: another NDOS command is under way\n");
            ssh_chan_exit(ch, 1);
        }
    } else if (!strncmp(cmd, "glos disktest ", 14)) {
        if (bdisk_test(cmd + 14) != 0) {
            say(ch, 1, "glos disktest: list | lba off|on | sum DISK LBA COUNT | copy DISK LBA COUNT TO LBA (disks in hexadecimal)\n");
            ssh_chan_exit(ch, 2);
        } else {
            say(ch, 0, "glos disktest: started; its lines are in the log (GLOS-DISKTEST)\n");
            ssh_chan_exit(ch, 0);
        }
    } else if (!strcmp(cmd, "glos panic")) {    /* (the suites': what a panic leaves at the PC. /SELFTEST alone) */
        if (!(vm.bi->flags & BI_F_SELFTEST)) {
            say(ch, 1, "glos panic: only under GLOS /SELFTEST\n");
            ssh_chan_exit(ch, 2);
        } else {
            panic("asked", 0);
        }
    } else if (!strcmp(cmd, "glos nmi") || !strcmp(cmd, "glos nmi storm")) {   /* (12-23, the suites': an NMI by
                                                   INT 2 into its gate, as the hardware's comes: survived and said;
                                                   storm: five at once, a panic. /SELFTEST alone) */
        if (!(vm.bi->flags & BI_F_SELFTEST)) {
            say(ch, 1, "glos nmi: only under GLOS /SELFTEST\n");
            ssh_chan_exit(ch, 2);
        } else {
            int k, n = cmd[8] ? 5 : 1;
            for (k = 0; k < n; k++)
                __asm__ volatile("int $2");
            say(ch, 0, "glos nmi: survived\n");
            ssh_chan_exit(ch, 0);
        }
    } else if (!strcmp(cmd, "glos fault")) {    /* (the suites': a kernel page fault's panic and what it tells of
                                                   the tables; first the guard against a kernel address unmapped
                                                   through an app's calls, which must refuse. /SELFTEST alone) */
        if (!(vm.bi->flags & BI_F_SELFTEST)) {
            say(ch, 1, "glos fault: only under GLOS /SELFTEST\n");
            ssh_chan_exit(ch, 2);
        } else {
            mm_unmap(FB_BASE);
            mm_guard_test();
            *(volatile u32 *)(FB_BASE + FB_MAX - 4) = 0;    /* (beyond any screen's mapping) */
        }
    } else if (!strcmp(cmd, "glos rtcstall")) { /* (the suites': the RTC's interrupt left up with C unread, a lost
                                                   edge, for IRQ 0's watch to re-arm: core/timer.c. /SELFTEST alone) */
        if (!(vm.bi->flags & BI_F_SELFTEST)) {
            say(ch, 1, "glos rtcstall: only under GLOS /SELFTEST\n");
            ssh_chan_exit(ch, 2);
        } else {
            timer_rtc_stall();
            ssh_chan_exit(ch, 0);
        }
    } else if (!strcmp(cmd, "glos uartstall")) {   /* (the suites': the cable line's next interrupt left unanswered, a
                                                   lost edge, for IRQ 0's watch to raise again: drv/uart.c. /SELFTEST
                                                   alone) */
        if (!(vm.bi->flags & BI_F_SELFTEST)) {
            say(ch, 1, "glos uartstall: only under GLOS /SELFTEST\n");
            ssh_chan_exit(ch, 2);
        } else {
            uart_stall();
            ssh_chan_exit(ch, 0);
        }
    } else if (!strcmp(cmd, "glos stuck")) {    /* (the suites': a thread that never lets go, for the scheduler's
                                                   watch to find after half a minute. /SELFTEST alone) */
        if (!(vm.bi->flags & BI_F_SELFTEST)) {
            say(ch, 1, "glos stuck: only under GLOS /SELFTEST\n");
            ssh_chan_exit(ch, 2);
        } else {
            net_stuck_test();
        }
    } else if (!strcmp(cmd, "glos gdb")) {
        char t[160];
        gdbp_arm(wake_ssh);
        ksnprintf(t, sizeof t, "glos gdb: the program stops when it next runs its 32-bit code, and waits for gdb\n"
                  "at port %u here: ssh -W localhost:%u, or ssh -L\n", GDBP_PORT, GDBP_PORT);
        say(ch, 0, t);
        ssh_chan_exit(ch, 0);
    } else if (!strcmp(cmd, "glos reboot --check") || !strcmp(cmd, "glos restart --check")
               || !strcmp(cmd, "glos exit --check") || !strcmp(cmd, "glos reboot --update --check")
               || !strcmp(cmd, "glos poweroff --check")) {
        /* (2.40) what would be ended without asking: the jobs and machines' programs running ("running: LINE (job
           N)"), for the Start menu to ask its user first. Exit 1 if any, 0 if none; nothing ends */
        u32 what = cmd[5] == 'p' ? ENDGO_POWEROFF : cmd[5] == 'r' && cmd[7] == 'b' ? ENDGO_REBOOT
                   : cmd[5] == 'r' ? ENDGO_RESTART : ENDGO_EXIT;
        ssh_chan_exit(ch, end_running(ch, what) ? 1 : 0);
    } else if (!strcmp(cmd, "glos reboot") || !strcmp(cmd, "glos reboot --force")
               || !strcmp(cmd, "glos reboot --update") || !strcmp(cmd, "glos reboot --end-dos")
               || !strcmp(cmd, "glos reboot --update --end-dos")) {  /* (Desktop 12-19: the update's Restart anyway) */
        int force = !strcmp(cmd + 11, " --force"), end_dos = strstr(cmd + 11, "--end-dos") != 0;
        int update = strstr(cmd + 11, "--update") != 0;
        if (!force && !end_dos && end_running(0, ENDGO_REBOOT)) {  /* (N6g.5: a machine's job too; 2.40: apps are
                                                   asked instead, not counted; --end-dos: DOS's ended, the apps
                                                   still asked, Desktop 12-19) */
            end_running(ch, ENDGO_REBOOT);      /* (2.40: which, a line each, for the Start menu) */
            say(ch, 1, "glos reboot: a job is running or waiting (glos kill it, or glos reboot --end-dos or --force)\n");
            ssh_chan_exit(ch, 1);
        } else if (force) {
            end_go(ch, ENDGO_REBOOT);
        } else {                                /* (2.40: the apps asked first; --update: an update's restart) */
            end_begin(ch, update ? GLOS_END_UPDATE : GLOS_END_RESTART, ENDGO_REBOOT);
        }
    } else if (!strcmp(cmd, "glos log") || !strcmp(cmd, "glos ps")) {
        char *buf = kmalloc(0x4000);
        u32 n = 0;
        u16 psp;
        if (!buf) {
            say(ch, 1, "glos: no memory\n");
            ssh_chan_exit(ch, 1);
            return 0;
        }
        if (cmd[5] == 'l') {
            n = klog_read(buf, 0x4000);
        } else {
            n = agent_ps(buf, 0x0C00);
            n += ndm_jobs(buf + n, 0x1400 - n);         /* (N6g.5: the machines the shell's lines run in) */
            n += app_ps(buf + n, 0x1000);
            psp = vm_current_psp();
            if (psp) {
                u32 mcb = ((u32)psp - 1) << 4, k;
                n += (u32)ksnprintf(buf + n, 0x3000 - n, "dos psp=%04x name=", psp);
                for (k = 0; k < 8 && vm_rd8(mcb + 8 + k) > ' '; k++)
                    buf[n++] = (char)vm_rd8(mcb + 8 + k);
                buf[n++] = '\n';
            }
            n += sched_ps(buf + n, 0x4000 - n);
        }
        ssh_chan_write(ch, 0, (const uint8_t *)buf, n);
        kfree(buf);
        ssh_chan_exit(ch, 0);
    } else if (!strcmp(cmd, "glos ssh") || !strncmp(cmd, "glos ssh ", 9)) {
        ssh_cmd(ch, cmd + 8);
    } else if (!strcmp(cmd, "glos kill")) {
        int k = agent_kill();                   /* (the system VM's job, or its one app's: 2026-12-14) */
        if (k == -1)
            k = ndm_kill_one();                 /* (N6g.5: else the one machine) */
        if (k != 0) {
            say(ch, 1, k == -3 ? "glos kill: several apps run (glos ps; glos kill N)\n"
                       : k == -2 ? "glos kill: several machines run (glos ndos list; glos ndos kill N)\n"
                       : "glos kill: nothing is running\n");
            ssh_chan_exit(ch, 1);
        } else {
            ssh_chan_exit(ch, 0);
        }
    } else if (!strcmp(cmd, "glos restart --stub")) {  /* (the suites': GLOS leaves with 200 where glos restart is
                                                   refused too, BI_F_NOSOFT, for the stub's own guard to be seen: no
                                                   jump into that sector, the BIOS's reset instead. /SELFTEST alone) */
        if (!(vm.bi->flags & BI_F_SELFTEST)) {
            say(ch, 1, "glos restart --stub: only under GLOS /SELFTEST\n");
            ssh_chan_exit(ch, 2);
        } else {
            ssh_chan_exit(ch, 0);
            agent_exit(1024, AGENT_RESTART);
        }
    } else if (!strcmp(cmd, "glos poweroff") || !strcmp(cmd, "glos poweroff --force")
               || !strcmp(cmd, "glos poweroff --end-dos")) {
        /* glos poweroff (the shell's SHUTDOWN; power management step 3, the owner's 2026-12-21), as glos reboot:
           a DOS job running refuses it (--end-dos: they end; --check above lists them), the apps asked first
           (2.40's "May we end?", why GLOS_END_POWEROFF), --force asks nobody; then as glos exit, and the PC off */
        int force = !strcmp(cmd + 13, " --force"), end_dos = strstr(cmd + 13, "--end-dos") != 0;
        if (!force && !end_dos && end_running(0, ENDGO_POWEROFF)) {
            end_running(ch, ENDGO_POWEROFF);
            say(ch, 1, "glos poweroff: a job is running or waiting (glos kill it, or glos poweroff --end-dos or "
                       "--force)\n");
            ssh_chan_exit(ch, 1);
        } else if (force) {
            end_go(ch, ENDGO_POWEROFF);
        } else {
            end_begin(ch, GLOS_END_POWEROFF, ENDGO_POWEROFF);
        }
    } else if (!strcmp(cmd, "glos exit") || !strcmp(cmd, "glos restart") || !strcmp(cmd, "glos exit --force")
               || !strcmp(cmd, "glos restart --force")) {
        int restart = cmd[5] == 'r', force = strstr(cmd, " --force") != 0;
        if (restart && (vm.bi->flags & BI_F_NOSOFT)) {
            /* (the volume's first sector isn't GLOS's boot code, as the loader found it: another boot manager's,
               GRUB's on the benches, 2026-12-13, where p4cuda's soft restart came back to GRUB's menu and bench
               E's to "NTLDR is missing". Refused, GLOS left running; the shell's RESTART and the Start menu's
               Restart GLOS come here too) */
            kprintf("GLOS-BOOT restart=refused why=boot-sector\n");
            say(ch, 1, "a soft restart isn't possible on this PC: GLOS wasn't started from its own boot code (another "
                       "boot manager starts it). `glos reboot` restarts the PC.\n");
            ssh_chan_exit(ch, 1);
        } else if (!force) {                    /* (2.40: the apps asked first) */
            end_begin(ch, restart ? GLOS_END_RESTART : GLOS_END_EXIT, restart ? ENDGO_RESTART : ENDGO_EXIT);
        } else {
            end_go(ch, restart ? ENDGO_RESTART : ENDGO_EXIT);
        }
    } else {
        say(ch, 1, "glos: no such command (glos ver, echo, run, shot, key, type, mouse, log, stat, ps, mem, net, tick, "
                   "joy, usb, pci, pnp, devices, temp, power, mtrr, services, kill, ssh, crypto, gdb, exit, restart, reboot, "
                   "poweroff)\n");
        ssh_chan_exit(ch, 127);
    }
    return 0;
}

/* The agent's output into a channel, while the client keeps up. */
static u32 agent_write(void *owner, int stream, const u8 *d, u32 n)
{
    struct ssh_chan *ch = owner;
    if (ssh_chan_pending(ch) > 0x8000)
        return 0;
    return ssh_chan_write(ch, stream, d, n);
}

static void agent_done(void *owner, u32 code) { ssh_chan_exit(owner, code); }

/* SFTP (kernel/ssh/sftp.c): on GLOS's own DOS, or the DOS server (dosnat.c). */
static int k_subsystem(struct ssh_chan *ch, const char *name)
{
    struct sftp *s;
    u32 i;
    for (i = 0; i < ARRAY_SIZE(sftps) && sftps[i]; i++) ;
    if (strcmp(name, "sftp") || i == ARRAY_SIZE(sftps) || !(s = sftp_open(ch))) {
        kprintf("GLOS-SSH subsystem=%s refused\n", name);
        return -1;
    }
    kprintf("GLOS-SSH subsystem=sftp\n");
    sftps[i] = s;
    ssh_chan_set_user(ch, s);
    return 0;
}

static void vnc_drop(void *arg) { (void)arg; }   /* (its channel's end is vnc_gone's) */

/* A direct-tcpip channel: to glos gdb's port here, once it is armed; to the VNC server's, 5900, when [vnc]
   enable is on (M10); nowhere else. */
static int k_tcpip(struct ssh_chan *ch, const char *host, uint32_t port)
{
    if (port == 5900 && (!strcmp(host, "localhost") || !strcmp(host, "127.0.0.1"))) {
        if (vnc_open(ch) != 0 || stream_add(ch, vnc_turn, vnc_drop, 0) != 0) {
            vnc_gone(ch);
            kprintf("GLOS-SSH forward to=%s:%u refused\n", host, port);
            return -1;
        }
        kprintf("GLOS-SSH forward to=vnc\n");
        return 0;
    }
    if (port != GDBP_PORT || gdb_chan || (strcmp(host, "localhost") && strcmp(host, "127.0.0.1"))
        || gdbp_attach(gdb_send) != 0) {
        kprintf("GLOS-SSH forward to=%s:%u refused\n", host, port);
        return -1;
    }
    gdb_chan = ch;
    kprintf("GLOS-SSH forward to=gdb\n");
    return 0;
}

/* ---- GLOS's shell at a channel (kernel/shell/shsess.c): a login (`ssh pc`: a session with a terminal), or
   a line to run (`ssh pc COMMAND`: a session with none, its end the command's exit code) */

#define NSHELL 12
static struct {
    struct ssh_chan *ch;
    struct shsess *s;
    u8 login;
    u8 command;                                 /* it runs a command for its client, and ends with it (sshd_commands) */
    u8 eof;                                     /* (C3d) its client's input has ended (an nc the line runs: its input's end) */
} shells[NSHELL];

static struct shsess *shell_of(const struct ssh_chan *ch)
{
    u32 i;
    for (i = 0; i < NSHELL; i++)
        if (shells[i].ch == ch)
            return shells[i].s;
    return 0;
}

static void shell_drop(struct ssh_chan *ch)
{
    u32 i;
    for (i = 0; i < ARRAY_SIZE(streams); i++)  /* (C3d) an nc whose input came on it lets go of it */
        if (streams[i].ch && streams[i].turn == nc_turn && ((struct ncat *)streams[i].arg)->win == ch)
            ((struct ncat *)streams[i].arg)->win = 0;
    for (i = 0; i < NSHELL; i++)
        if (shells[i].ch == ch) {
            shsess_kill_job(shells[i].s);
            shsess_free(shells[i].s);
            if (shells[i].command)
                commands--;
            shells[i].command = 0;
            shells[i].ch = 0;
            shells[i].s = 0;
        }
}

static int k_shell(struct ssh_chan *ch, uint32_t cols, uint32_t rows)
{
    u32 i;
    for (i = 0; i < NSHELL; i++)
        if (!shells[i].ch) {
            if (!(shells[i].s = shsess_new(cols, rows, wake_ssh_arg, 0)))
                break;
            shells[i].ch = ch;
            shells[i].login = 1;
            shells[i].eof = 0;
            kprintf("GLOS-SSH shell terminal=%ux%u\n", cols, rows);
            return 0;
        }
    kprintf("GLOS-SSH shell refused\n");
    return -1;
}

static int shell_line(struct ssh_chan *ch, const char *line)
{
    u32 i;
    for (i = 0; i < NSHELL; i++)
        if (!shells[i].ch) {
            if (!(shells[i].s = shsess_exec(line, wake_ssh_arg, 0)))
                break;
            shells[i].ch = ch;
            shells[i].login = 0;
            shells[i].command = 1;
            shells[i].eof = 0;
            commands++;
            return 0;
        }
    return -1;
}

/* ---- the server's own commands (`glos NAME`: k_exec) for a shell's session, which has them as commands of
   its own (kernel/shell/shsess.c): asked for from the session's thread, run here on a channel with no
   connection, whose output is the session's and whose exit ends the command there. */

static void k_gone(struct ssh_chan *ch);

static struct {
    struct shsess *s;
    struct ssh_chan *ch;
    volatile u8 state;                          /* 0 free, 1 asked, 2 running, 3 its session has gone */
    volatile u8 brk;                            /* (C3b) Ctrl+C typed at its shell: its stream told (asks_turn) */
    char line[512];
    struct ncat *in;                            /* (C3d) the command takes input (nc): the session's goes to it ... */
    u8 tin[1024];                               /* ... typed (a session with no SSH channel) or its < file's,
                                                   staged by any thread, given it by asks_turn */
    volatile u32 tin_h, tin_t;
    volatile u8 tin_eof, typed;
    volatile u8 esc_stops;                      /* (DEFRAG) what is typed at its shell: Esc, Q or Ctrl+C stop it */
    volatile u8 go;                             /* (DEFRAG) Enter typed there, for its stream */
} asks[NSHELL];

/* (C3d) The command a session runs, or -1. */
static int ask_of_session(const struct shsess *s)
{
    u32 i;
    for (i = 0; i < NSHELL; i++)
        if (asks[i].state == 2 && asks[i].s == s)
            return (int)i;
    return -1;
}

/* (DEFRAG) The session of the shell whose ask runs on ch, or 0; esc_stops: what is typed there stops it. */
static struct shsess *ask_session_of(struct ssh_chan *ch, int esc_stops)
{
    u32 i;
    for (i = 0; i < NSHELL; i++)
        if (asks[i].state == 2 && asks[i].ch == ch) {
            if (esc_stops)
                asks[i].esc_stops = 1;
            return asks[i].s;
        }
    return 0;
}

int sshd_ask_wants(struct shsess *s)
{
    u32 f = irq_save();
    int i = ask_of_session(s), r = i >= 0 && (asks[i].in || asks[i].esc_stops);
    irq_restore(f);
    return r;
}

u32 sshd_ask_input(struct shsess *s, const u8 *d, u32 n, int typed)
{
    u32 f = irq_save(), k = 0;
    int i = ask_of_session(s);
    if (i >= 0 && asks[i].esc_stops && !asks[i].in) {  /* (DEFRAG: Esc, Q or Ctrl+C stop it; the rest is dropped) */
        for (; k < n; k++)
            if (defrag_key(d, n, k) == 1)
                asks[i].brk = 1;
            else if (defrag_key(d, n, k) == 2)
                asks[i].go = 1;
    } else if (i >= 0 && asks[i].in) {
        u32 room = sizeof asks[i].tin - (asks[i].tin_t - asks[i].tin_h);
        for (; k < n && k < room; k++)
            asks[i].tin[(asks[i].tin_t + k) % sizeof asks[i].tin] = d[k];
        asks[i].tin_t += k;
        asks[i].typed = (u8)typed;
    }
    irq_restore(f);
    if (k)
        wake_ssh();
    return k;
}

void sshd_ask_eof(struct shsess *s)
{
    u32 f = irq_save();
    int i = ask_of_session(s);
    if (i >= 0)
        asks[i].tin_eof = 1;
    irq_restore(f);
    wake_ssh();
}

/* (C3d) nc's input. Run for a shell's session: the session's (its SSH channel's bytes straight here, held so its
   window opens as they go out; or typed, or its < file, staged), and its typing a terminal's or not. Run on a
   connection's channel: that channel's, held. */
static void nc_borrow(struct ssh_chan *ch, struct ncat *c)
{
    u32 i, j;
    for (i = 0; i < NSHELL; i++)
        if (asks[i].state == 2 && asks[i].ch == ch) {
            asks[i].in = c;
            c->ask = (int)i + 1;
            c->cooked = (u8)shsess_tty(asks[i].s);
            for (j = 0; j < NSHELL; j++)
                if (shells[j].ch && shells[j].s == asks[i].s) {
                    c->win = shells[j].ch;
                    ssh_chan_hold(c->win);
                    if (shells[j].eof && !shsess_ext_in(asks[i].s))
                        c->in_eof = 1;          /* (its client's input ended before nc began) */
                }
            shsess_poke(asks[i].s);             /* (its < file may be given now) */
            return;
        }
    c->win = ch;
    ssh_chan_hold(ch);
}

static void nc_give_back(struct ncat *c)
{
    if (!c->ask)
        return;
    if (asks[c->ask - 1].in == c)
        asks[c->ask - 1].in = 0;
    if (c->win)
        ssh_chan_unhold(c->win);                /* (the shell's channel: its window as before) */
    c->win = 0;
}

int sshd_ask(struct shsess *s, const char *line)
{
    u32 i, f;
    if (strlen(line) >= sizeof asks[0].line)
        return -1;
    f = irq_save();
    for (i = 0; i < NSHELL && asks[i].state; i++)
        ;
    if (i < NSHELL) {
        asks[i].s = s;
        strcpy(asks[i].line, line);
        asks[i].brk = 0;
        asks[i].in = 0;
        asks[i].tin_h = asks[i].tin_t = 0;
        asks[i].tin_eof = 0;
        asks[i].esc_stops = 0;
        asks[i].go = 0;
        asks[i].state = 1;
    }
    irq_restore(f);
    if (i == NSHELL)
        return -1;
    wake_ssh();
    return 0;
}

/* (C3b) Ctrl+C typed at the shell while a command it asked for runs: that command's stream is told. */
void sshd_ask_break(struct shsess *s)
{
    u32 i, f = irq_save();
    for (i = 0; i < NSHELL; i++)
        if (asks[i].state == 2 && asks[i].s == s)
            asks[i].brk = 1;
    irq_restore(f);
    wake_ssh();
}

void sshd_ask_gone(struct shsess *s)
{
    u32 i, f = irq_save();
    for (i = 0; i < NSHELL; i++)
        if (asks[i].state && asks[i].s == s)
            asks[i].state = asks[i].state == 1 ? 0 : 3;
    irq_restore(f);
    wake_ssh();
}

static uint32_t ask_out(void *user, int stream, const uint8_t *d, uint32_t n)
{
    u32 i = (u32)user - 1;
    return asks[i].state == 2 ? shsess_feed(asks[i].s, stream, d, n) : n;
}

static void ask_done(void *user, uint32_t status)
{
    u32 i = (u32)user - 1;
    if (asks[i].state == 2)
        shsess_fed(asks[i].s, (int)status);
    asks[i].state = 0;
}

static void asks_turn(void)
{
    u32 i;
    for (i = 0; i < NSHELL; i++) {
        if (asks[i].state == 1) {
            if (!(asks[i].ch = ssh_chan_local(&ops, (void *)(i + 1), ask_out, ask_done))) {
                shsess_fed(asks[i].s, 1);
                asks[i].state = 0;
                continue;
            }
            asks[i].state = 2;
            k_exec(asks[i].ch, asks[i].line);
        }
        if (asks[i].state == 3) {               /* its session went from under it */
            k_gone(asks[i].ch);
            ssh_chan_local_free(asks[i].ch);
            asks[i].state = 0;
        } else if (asks[i].state == 2) {
            if (asks[i].brk) {
                asks[i].brk = 0;
                stream_break(asks[i].ch);
            }
            if (asks[i].go) {
                asks[i].go = 0;
                stream_go(asks[i].ch);
            }
            while (asks[i].in && asks[i].tin_t != asks[i].tin_h) {     /* (C3d) its staged input, as it has room */
                u8 b[256];
                u32 f = irq_save(), k = asks[i].tin_t - asks[i].tin_h, j, room = NC_RING - asks[i].in->in_n;
                if (k > sizeof b)
                    k = sizeof b;
                if (k > room)
                    k = room;
                for (j = 0; j < k; j++)
                    b[j] = asks[i].tin[(asks[i].tin_h + j) % sizeof asks[i].tin];
                asks[i].tin_h += k;
                irq_restore(f);
                if (!k)
                    break;
                nc_feed(asks[i].in, b, k, asks[i].typed, 0);
                shsess_poke(asks[i].s);         /* (room again: more of its < file) */
            }
            if (asks[i].in && asks[i].tin_eof && asks[i].tin_t == asks[i].tin_h) {
                asks[i].tin_eof = 0;
                asks[i].in->in_eof = 1;
                stream_at(timer_ticks());
            }
            ssh_chan_local_turn(asks[i].ch);
        }
    }
}

static void k_resize(struct ssh_chan *ch, uint32_t cols, uint32_t rows)
{
    struct shsess *s = shell_of(ch);
    if (s)
        shsess_resize(s, cols, rows);
}

/* What the sessions have written, to their channels; one that has ended, its channel's end. */
static void shells_turn(void)
{
    static u8 buf[2048];
    u32 i, n;
    int code, stream;
    shsess_turn();
    for (i = 0; i < NSHELL; i++) {
        if (!shells[i].ch)
            continue;
        int wrote = 0;
        for (stream = 0; stream < 2; stream++)
            while (ssh_chan_pending(shells[i].ch) < 0x8000
                   && (n = shsess_read(shells[i].s, stream, buf, sizeof buf)) != 0) {
                ssh_chan_write(shells[i].ch, stream, buf, n);
                wrote = 1;
            }
        /* (its end a turn after its last words, not with them: the exit status, EOF and CLOSE went in the same
           burst as a program's last line, and a client sharing one connection (OpenSSH's ControlMaster) lost
           that line when GLOS left just after: apishell's "ended", ROSS's S5 gate, 2026-12-04) */
        if (!wrote && shsess_ended(shells[i].s, &code) && !shsess_waiting(shells[i].s)) {  /* (its last words gone) */
            struct ssh_chan *ch = shells[i].ch;
            closing_add(ch);                    /* (counted on until its channel is gone: sshd_commands) */
            shell_drop(ch);
            ssh_chan_exit(ch, (u32)code);
        }
    }
}

static void k_data(struct ssh_chan *ch, const uint8_t *d, uint32_t n)
{
    if (shell_of(ch)) {                         /* (what its ring has no room for is lost: 4 KB typed ahead) */
        int i = ask_of_session(shell_of(ch));
        if (i >= 0 && asks[i].in && !shsess_ext_in(shell_of(ch))) {
            nc_feed(asks[i].in, d, n, 1, 1);    /* (C3d: its command takes the input: nc) */
            return;
        }
        shsess_write(shell_of(ch), d, n);
        return;
    }
    if (vnc_owns(ch)) {
        vnc_input(ch, d, n);
        return;
    }
    if (ch == gdb_chan) {
        gdbp_input(d, n);
        return;
    }
    {
        u32 i, k;

        for (i = 0; i < ARRAY_SIZE(streams); i++)
            if (streams[i].ch == ch && streams[i].turn == ndos_turn) {
                ndcmd_input(streams[i].arg, d, n);      /* (a native machine's keys) */
                return;
            } else if (streams[i].ch == ch && streams[i].turn == ping_turn) {
                for (k = 0; k < n; k++)                 /* (C3b: Ctrl+C ends a PING -t, a TRACERT) */
                    if (d[k] == 3)
                        stream_break(ch);
                return;
            } else if (streams[i].ch == ch && streams[i].turn == nc_turn) {
                nc_feed(streams[i].arg, d, n, 0, 1);    /* (C3d: nc's input, every byte) */
                return;
            } else if (streams[i].ch == ch && streams[i].turn == defrag_turn) {
                for (k = 0; k < n; k++)                 /* (DEFRAG: Esc, Q or Ctrl+C stop it; Enter starts) */
                    if (defrag_key(d, n, k) == 1)
                        stream_break(ch);
                    else if (defrag_key(d, n, k) == 2)
                        stream_go(ch);
                return;
            }
    }
    if (sftp_of(ch))
        sftp_input(sftp_of(ch), d, n);
}

static void k_eof(struct ssh_chan *ch)
{
    if (shell_of(ch)) {                         /* nothing more will be typed: a login's end; a line being run
                                                   has no use for what is typed, and goes on */
        u32 i;
        int k = ask_of_session(shell_of(ch));
        for (i = 0; i < NSHELL; i++)
            if (shells[i].ch == ch)
                shells[i].eof = 1;
        if (k >= 0 && asks[k].in && !shsess_ext_in(shell_of(ch)) && !shsess_tty(shell_of(ch))) {
            asks[k].in->in_eof = 1;             /* (C3d) nc's input has ended (an SSH client's, a command's) */
            stream_at(timer_ticks());
            return;
        }
        for (i = 0; i < NSHELL; i++)
            if (shells[i].ch == ch && shells[i].login) {
                shell_drop(ch);
                ssh_chan_exit(ch, 0);
            }
        return;
    }
    if (vnc_owns(ch)) {                         /* (the viewer has gone: its side closes too) */
        ssh_chan_close(ch);
        return;
    }
    if (ch == gdb_chan) {                       /* gdb has gone: its side closes too, and the program runs on */
        gdbp_detach();
        ssh_chan_close(ch);
        return;
    }
    {
        u32 i;

        for (i = 0; i < ARRAY_SIZE(streams); i++)
            if (streams[i].ch == ch && streams[i].turn == ndos_turn) {
                ndcmd_input_end(streams[i].arg);        /* (a wait for a key now ends its machine) */
                return;
            } else if (streams[i].ch == ch && streams[i].turn == nc_turn) {
                ((struct ncat *)streams[i].arg)->in_eof = 1;    /* (C3d: its side ends once the input is out) */
                stream_at(timer_ticks());
                return;
            }
    }
    if (sftp_of(ch))
        sftp_eof(sftp_of(ch));
}

static void k_gone(struct ssh_chan *ch)
{
    closing_gone(ch);
    shell_drop(ch);
    vnc_gone(ch);
    if (ch == gdb_chan) {
        gdbp_detach();
        gdb_chan = 0;
    }
    agent_drop(ch);
    streams_gone(ch);
    if (sftp_of(ch))
        sftp_close(sftp_of(ch));
}

static void sftp_turn(void)
{
    u32 i;
    for (i = 0; i < ARRAY_SIZE(sftps); i++)
        if (sftps[i] && sftp_service(sftps[i]) < 0) {
            sftp_free(sftps[i]);
            sftps[i] = 0;
        }
}

static int k_password(void *io, const uint8_t *pw, uint32_t len);
static uint32_t k_msec(void);
static const struct ssh_ops ops = { k_alloc, k_free, k_send, k_log, k_exec, k_subsystem, k_data, k_eof, k_gone, k_tcpip,
                                    k_shell, k_resize, k_password, k_msec };

static void finish(struct sconn *s, const char *why)
{
    ssh_conn_free(s->conn);
    s->conn = NULL;
    s->ending = 0;
    kprintf("GLOS-SSH close slot=%u why=%s\n", (u32)(s - conns), why);
    s->ssh_done = 1;
    kick_net();
}

/* A connection refused because every slot was taken (busy_at): the one logged in with no channel open longest, for
   IDLE_GIVE_WAY at least, closed for it (an idle ssh master: its client makes a new one when next used), so that a
   try again gets in. Only then: an `ssh -N -L` tunnel with nothing flowing has no channel either, and stays while
   no one is turned away. One a refusal; a refusal forgotten after a minute. */
static void give_way_turn(void)
{
    u32 now = timer_ticks(), best = 0, i, pick = NCONN, busy;
    for (i = 0; i < NCONN; i++) {
        struct sconn *s = &conns[i];
        if (!s->used || !s->conn || s->ssh_done || !ssh_conn_authenticated(s->conn) || ssh_conn_channels(s->conn)) {
            conns[i].nochan_since = 0;
            continue;
        }
        if (!s->nochan_since)
            s->nochan_since = now ? now : 1;    /* (not now | 1: that is a tick ahead half the time, and a check in
                                                   the same tick then read -1, 4,194,303 s idle: a connection that had
                                                   just finished a command given away, the floppy case's install
                                                   cut off, 2026-12-10) */
        else if ((s32)(now - s->nochan_since) >= (s32)IDLE_GIVE_WAY && now - s->nochan_since >= best)
            best = now - s->nochan_since, pick = i;
    }
    busy = busy_at;
    if (!busy)
        return;
    for (i = 0; i < NCONN; i++)                 /* (one closing already, its output going: its slot is soon free, for
                                                   the parked one; an idle master isn't closed for nothing, 486 sshfull
                                                   2026-12-18. Not past half of PARK_TICKS: one slow to drain doesn't
                                                   hold the give-way back) */
        if (conns[i].used && conns[i].ssh_done && (s32)(now - busy) < (s32)(PARK_TICKS / 2))
            return;
    if (pick < NCONN) {
        kprintf("GLOS-SSH idle-close slot=%u idle=%us: a connection waits or was refused, every slot taken\n", pick,
                best / 1024);
        finish(&conns[pick], "idle-gave-way");
        busy_at = 0;
    } else if ((s32)(now - busy) > 60 * 1024)  /* (signed: the net thread may have set it after now was read) */
        busy_at = 0;
}

/* The connection a command came from: its channel's, or for a shell's ask (asks_turn: a local channel) the
   shell's own client's if an SSH client holds that shell; NULL for the PC's own console. */
static struct sconn *conn_of(struct ssh_chan *ch)
{
    struct sconn *s = ssh_chan_io(ch);
    struct shsess *as;
    u32 i;
    if (s || !(as = ask_session_of(ch, 0)))
        return s;
    for (i = 0; i < NSHELL; i++)
        if (shells[i].s == as && shells[i].ch)
            return ssh_chan_io(shells[i].ch);
    return NULL;
}

/* glos ssh: the connections, a line each, and where the ssh thread is. glos ssh reset (the owner, 2026-12-04:
   "We need a way to reset the SSH pool from the console", after a DOS program wedged on the P3 and its clients'
   commands, queued behind it, held every slot): every connection but the one that asked is closed at once, as
   if its client had gone (finish: each channel's job killed or taken off the queue, its shell ended, its files
   closed), and the net thread resets it without waiting for its output (LINGER). From the PC's own console
   (GLOS SSH RESET at its shell) that is every connection. Run here, on the ssh thread, between connections'
   input: k_send's wait is bounded (SEND_STALL), so the thread always comes round to it. */
/* Every connection but keep's closed at once (finish), the net thread to reset it (s->reset). The ssh thread's. */
static u32 reset_all(struct sconn *keep)
{
    u32 i, n = 0;
    agent_pause(1);                             /* (the connections' queued jobs taken off before any begins) */
    for (i = 0; i < NCONN; i++) {
        struct sconn *s = &conns[i];
        if (!s->used || s->ssh_done || s == keep)
            continue;
        s->reset = 1;                           /* (before ssh_done: the net thread reads them in that order) */
        if (s->conn) {
            finish(s, "reset");
        } else {
            s->ssh_done = 1;
            kick_net();
        }
        n++;
    }
    agent_pause(0);
    return n;
}

/* The owner, 2026-12-05: the console's way in is a hotkey, Ctrl+Alt+Shift+S (vkbc.c), as the kill's is: a DOS
   program that runs, or has wedged, has the keyboard, and GLOS's prompt never sees GLOS SSH RESET typed then. */
static volatile u8 reset_hotkey;
void sshd_reset_hotkey(void)
{
    reset_hotkey = 1;
    wake_ssh();
}

static void ssh_cmd(struct ssh_chan *ch, const char *w)
{
    struct sconn *me = conn_of(ch);
    char b[160];
    u32 i, n = 0;
    while (*w == ' ')
        w++;
    if (!*w) {
        for (i = 0; i < NCONN; i++) {
            const struct sconn *s = &conns[i];
            u32 ip = s->ip;
            if (!s->used)
                continue;
            n = (u32)ksnprintf(b, sizeof b, "ssh slot=%u from=%u.%u.%u.%u for=%us %s%s%s\n", i, ip & 0xFF,
                               (ip >> 8) & 0xFF, (ip >> 16) & 0xFF, ip >> 24, (timer_ticks() - s->since) / 1024,
                               s->ssh_done ? "closing" : s->conn && ssh_conn_authenticated(s->conn) ? "open" : "login",
                               ring_used(&s->tx) ? " sending" : "", s == me ? " (this one)" : "");
            ssh_chan_write(ch, 0, (const uint8_t *)b, n);
        }
        n = (u32)ksnprintf(b, sizeof b, "ssh thread in=%s turns=%u commands=%u\n", ssh_in, turns, commands);
        ssh_chan_write(ch, 0, (const uint8_t *)b, n);
        ssh_chan_exit(ch, 0);
        return;
    }
    if ((w[0] | 32) != 'r' || (w[1] | 32) != 'e' || (w[2] | 32) != 's' || (w[3] | 32) != 'e' || (w[4] | 32) != 't'
        || (w[5] && w[5] != ' ')) {
        say(ch, 1, "glos ssh [reset]\n");
        ssh_chan_exit(ch, 1);
        return;
    }
    n = reset_all(me);
    kprintf("GLOS-SSH reset closed=%u by=%s\n", n, me ? "ssh" : "console");
    ksnprintf(b, sizeof b, "glos ssh reset: %u connection%s closed\n", n, n == 1 ? "" : "s");
    say(ch, 0, b);
    ssh_chan_exit(ch, 0);
}

static void ssh_main(void *arg)
{
    static u8 buf[4096];
    int i;
    (void)arg;
    for (;;) {
        u32 f;
        __asm__ volatile("pushfl; popl %0; cli" : "=r"(f) :: "memory");
        if (!ssh_kick) {
            u32 until = timer_ticks() + 1024;
            if (stream_due && (s32)(stream_due - until) < 0)
                until = stream_due;
            if ((s32)(until - timer_ticks()) > 0)
                thread_wait(&sshq, until);
        }
        ssh_kick = 0;
        if (f & 0x200)
            sti();
        if (reset_hotkey) {
            reset_hotkey = 0;
            kprintf("GLOS-SSH reset closed=%u by=hotkey\n", reset_all(NULL));
        }
        for (i = 0; i < NCONN; i++) {
            struct sconn *s = &conns[i];
            u32 n;
            if (!s->used || s->ssh_done)
                continue;
            if (!s->conn) {
                s->conn = ssh_conn_new(&srv, s);
                if (!s->conn) {
                    finish(s, "no-memory");
                    continue;
                }
                kprintf("GLOS-SSH connect slot=%u\n", (u32)i);
            }
            ssh_in = "input";                   /* (a request's own work: a command, a file, an exec) */
            while ((n = ring_get(&s->rx, buf, sizeof buf)) != 0)
                if (ssh_conn_input(s->conn, buf, n) != 0)
                    break;
            if (!s->conn)
                continue;
            if (s->net_closed)
                finish(s, s->stalled ? "stalled" : "peer");
            else if (ssh_conn_input(s->conn, buf, 0) != 0)
                finish(s, "protocol");
            else if (!ssh_conn_authenticated(s->conn) && timer_ticks() - s->since > GRACE)
                finish(s, "login-grace");
        }
        ssh_in = "idle";
        give_way_turn();
        ssh_in = "agent";
        agent_service(agent_write, agent_done);
        ssh_in = "asks";
        asks_turn();
        ssh_in = "shells";
        shells_turn();
        ssh_in = "sftp";
        sftp_turn();
        ssh_in = "streams";
        streams_turn();
        ssh_in = "vnc-keys";
        vnc_keys_turn();                        /* (keys a viewer sent, that the keyboard hadn't room for yet) */
        ssh_in = "gdb";
        gdbp_turn();
        ssh_in = "wait";
        for (i = 0; i < NCONN; i++)             /* (for sshd_ending, read from other threads: the connections are
                                                   this thread's) */
            conns[i].ending = conns[i].used && conns[i].conn && ssh_conn_ending(conns[i].conn) > 0;
        turns++;                                /* (a turn done: what it found to say is queued, "ending" is of now) */
        if (reboot_asked && !reboot_at) {       /* (the apps asked to end, ended after five seconds; then the reset) */
            if (!app_count() || timer_ticks() - reboot_asked > REBOOT_WAIT) {
                if (app_count())
                    kprintf("GLOS-WARN reboot-apps-left n=%u: reset all the same\n", app_count());
                reboot_at = (timer_ticks() + 512) | 1;
                stream_at(reboot_at);
            } else {
                app_exit_turn();
            }
        }
        if (reboot_at) {
            if ((s32)(timer_ticks() - reboot_at) >= 0) {
                kprintf("GLOS-REBOOT\n");
                power_flush("reboot");          /* (the volumes' held writes, the disks' caches: the owner's 12-22) */
                kprintf_flush(1);
                vm_quiet_for_reset();
                cpu_reboot();
            }
            stream_at(reboot_at);
        }
    }
}

int sshd_on(void) { return ssh_is_on; }

/* (sshauth.c) A host key to make: none was there, and there is a network to be reached on (with none, nothing is
   made: a PC that can't be reached needs none, and its timing alone would make a thin one). */
int sshd_hostkey_wanted(int *seeded)
{
    *seeded = hostkey_seeded;
    return hostkey_wanted && net_listening;
}

static int rings(void)
{
    int i;
    for (i = 0; i < NCONN; i++) {
        if (!conns[i].rx.buf)
            conns[i].rx.buf = kmalloc(RING);
        if (!conns[i].tx.buf)
            conns[i].tx.buf = kmalloc(RING);
        if (!conns[i].rx.buf || !conns[i].tx.buf)
            return -1;
    }
    return 0;
}

/* (the config thread: sshauth.c) The host key made at first start: connections are taken from now on. */
void sshd_hostkey(const u8 sk[64], const u8 pk[32])
{
    u32 f;
    if (rings() != 0) {
        hostkey_wanted = 0;                     /* (asked no more: the config thread would make keys for ever) */
        kprintf("GLOS-SSH off reason=no-memory\n");
        return;
    }
    memcpy(srv.host_sk, sk, 64);
    memcpy(srv.host_pk, pk, 32);
    f = irq_save();
    hostkey_wanted = 0;
    ssh_is_on = 1;
    irq_restore(f);
    wake_ssh();
}

/* (the SSH thread) Password logins: sshauth.c's answer for this connection's address; a wrong one's failure is
   answered a second late, so the thread is woken then. */
static int k_password(void *io, const uint8_t *pw, uint32_t len)
{
    struct sconn *s = io;
    int r = sshauth_password(s->ip, pw, len);
    if (pw && r == 0)
        stream_at((timer_ticks() + 1024 + 16) | 1);
    return r;
}

static uint32_t k_msec(void) { return timer_ticks() * 1000u / 1024u; }

void sshd_start(const struct bootinfo *bi)
{
    int i;
    srv.n_authkeys = ssh_parse_authkeys(bi->authkeys, bi->authkeys_len, srv.authkeys, SSH_MAX_AUTHKEYS);
    srv.ops = &ops;
    srv.version = "SSH-2.0-GLOS_M3";
    ssh_exit_hook = kprintf_drain;              /* (#90: a command's log lines out at COM1 before its exit status) */
    agent_init(wake_ssh);
    dos_init(wake_ssh);
    if (!bi->hostkey_len) {
        /* (the owner, 2026-12-03: every install a host of its own) none yet: the config thread makes one once there
           is randomness enough (sshauth.c), and SSH takes connections from then on */
        hostkey_wanted = 1;
        hostkey_seeded = bi->seed_len == sizeof bi->seed;
        kprintf("GLOS-SSH off reason=no-hostkey: one is made at first start\n");
    } else if (ssh_parse_privkey(bi->hostkey, bi->hostkey_len, srv.host_sk, srv.host_pk) != 0) {
        kprintf("GLOS-SSH off reason=bad-hostkey\n");
    } else {
        ssh_is_on = 1;                          /* (connections are taken; the thread runs either way: the sessions
                                                   of apps and of the PC's own screen ask GLOS's own commands of it) */
    }
    if (ssh_is_on && rings() != 0)
        panic("sshd-rings", NULL);
    (void)i;
    ssh_thread = thread_create_sized("ssh", PRIO_BULK, ssh_main, NULL, SSH_STACK);
    if (!ssh_thread)
        panic("thread-create", NULL);
}
