/* Host test for the virtual 16550A (kernel/vm/vcom.c): what programs do to a serial port, at GLOS's ticks (1024 a
 * second). A probe's scratch register, FIFO and loopback checks; the log's back end (bytes at once); a paced one
 * at 9600 and 115,200 baud (THRE and TEMT a character's time apart); THRE, receive, time-out, line status and
 * modem status interrupts as edges while OUT2 is set; a null-modem pair; an overrun; a back end's own speed. */
#include <stdio.h>
#include <string.h>
#include "vcom.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* A back end for the tests: what was put, what is waiting to come, its modem lines and errors. */
struct wire {
    u8 out[4096];
    unsigned nout, room;        /* room: how many more it takes (~0u: any) */
    u8 in[4096];
    unsigned inh, inn;
    u8 msr, err, mcr;
    u32 asked, got;             /* set(): the speed asked; the speed it says it set (0: as asked) */
    u8 asked_lcr;
    unsigned sets;              /* set()'s calls */
    int brk, empty;
};

static unsigned w_put(void *ctx, const u8 *b, unsigned n)
{
    struct wire *w = ctx;
    unsigned i;
    for (i = 0; i < n && w->room; i++) {
        w->out[w->nout++] = b[i];
        if (w->room != ~0u)
            w->room--;
    }
    return i;
}

static unsigned w_get(void *ctx, u8 *b, unsigned n)
{
    struct wire *w = ctx;
    unsigned i;
    for (i = 0; i < n && w->inh < w->inn; i++)
        b[i] = w->in[w->inh++];
    return i;
}

static int w_set(void *ctx, u32 baud, u8 lcr, u32 *got)
{
    struct wire *w = ctx;
    w->asked = baud, w->asked_lcr = lcr;
    w->sets++;
    *got = w->got ? w->got : baud;
    return 0;
}

static void w_brk(void *ctx, int on) { ((struct wire *)ctx)->brk = on; }
static void w_lines(void *ctx, u8 mcr) { ((struct wire *)ctx)->mcr = mcr; }
static u8 w_modem(void *ctx) { return ((struct wire *)ctx)->msr; }
static u8 w_errors(void *ctx) { struct wire *w = ctx; u8 e = w->err; w->err = 0; return e; }
static int w_empty(void *ctx) { return ((struct wire *)ctx)->empty; }

static const struct vcom_ops paced_ops = {w_put, w_get, w_set, w_brk, w_lines, w_modem, w_errors, w_empty, 1, 0};
static const struct vcom_ops log_ops = {w_put, w_get, 0, 0, w_lines, w_modem, 0, 0, 0, 0};

static int edges;
static void on_irq(void *owner) { (void)owner; edges++; }

static void divisor(struct vcom *c, unsigned div, u8 lcr, u32 t)
{
    vcom_out(c, 3, 0x80, t);
    vcom_out(c, 0, (u8)div, t);
    vcom_out(c, 1, (u8)(div >> 8), t);
    vcom_out(c, 3, lcr, t);
}

static void fresh(struct wire *w)
{
    memset(w, 0, sizeof *w);
    w->room = ~0u;
    w->msr = 0xB0;
    w->empty = 1;
}

int main(void)
{
    struct vcom c, d;
    struct wire w, w2;
    struct vcom_pipe_end pa, pb;
    u32 t = 1000;
    int i;
    u8 v;

    /* A probe: the scratch register keeps what is written; FCR C7h shows the FIFOs (IIR C0h); loopback's MSR is
       MCR's outputs; a byte written in loopback comes back after a character's time, with no interrupt out. */
    fresh(&w);
    vcom_init(&c, &paced_ops, &w, on_irq, 0, t);
    vcom_out(&c, 7, 0x5A, t);
    CHECK(vcom_in(&c, 7, t) == 0x5A);
    CHECK((vcom_in(&c, 2, t) & 0xC0) == 0);
    vcom_out(&c, 2, 0xC7, t);
    CHECK((vcom_in(&c, 2, t) & 0xC0) == 0xC0);
    CHECK(c.trigger == 14);
    vcom_out(&c, 4, 0x1F, t);                   /* loopback, DTR RTS OUT1 OUT2 */
    CHECK((vcom_in(&c, 6, t) & 0xF0) == 0xF0);
    vcom_out(&c, 4, 0x10, t);
    CHECK((vcom_in(&c, 6, t) & 0xF0) == 0x00);
    divisor(&c, 1, 0x03, t);                    /* 115,200 8N1 */
    vcom_out(&c, 1, 0x0F, t);
    edges = 0;
    vcom_out(&c, 0, 0x41, t);
    CHECK(!(vcom_in(&c, 5, t) & 0x01));
    vcom_poll(&c, t + 1);
    CHECK((vcom_in(&c, 5, t + 1) & 0x61) == 0x61);
    CHECK(vcom_in(&c, 0, t + 1) == 0x41);
    CHECK(edges == 0 && w.nout == 0);           /* (loopback: nothing out, on the wire or to the PIC) */

    /* The log's back end: every byte at once, the transmitter always empty. */
    fresh(&w);
    vcom_init(&c, &log_ops, &w, on_irq, 0, t);
    for (i = 0; i < 40; i++)
        vcom_out(&c, 0, (u8)('a' + i % 26), t);
    CHECK(w.nout == 40 && w.out[0] == 'a' && w.out[39] == 'n');
    CHECK((vcom_in(&c, 5, t) & 0x60) == 0x60);

    /* Paced at 9600 8N1: a character is 1.04 ms. One byte: THRE at once (it is in the shift register), TEMT and
       the wire a tick later than one tick. */
    fresh(&w);
    t = 5000;
    vcom_init(&c, &paced_ops, &w, on_irq, 0, t);
    divisor(&c, 12, 0x03, t);
    CHECK(w.sets == 0 && vcom_baud(&c) == 9600);       /* (as the line was opened: nothing to tell) */
    vcom_out(&c, 0, 'X', t);
    CHECK((vcom_in(&c, 5, t) & 0x60) == 0x20);
    CHECK((vcom_in(&c, 5, t + 1) & 0x60) == 0x20 && w.nout == 0);
    CHECK((vcom_in(&c, 5, t + 2) & 0x60) == 0x60 && w.nout == 1 && w.out[0] == 'X');
    /* ... TEMT also waits for the back end's own transmitter. */
    w.empty = 0;
    CHECK((vcom_in(&c, 5, t + 3) & 0x60) == 0x20);
    w.empty = 1;
    /* With the FIFOs off a second byte waits in the holding register: THRE off until the first has gone. */
    t += 10;
    vcom_out(&c, 0, '1', t);
    vcom_out(&c, 0, '2', t);
    CHECK((vcom_in(&c, 5, t) & 0x20) == 0);
    vcom_out(&c, 0, '3', t);                    /* (over a full holding register: lost) */
    CHECK(c.overruns == 1);
    vcom_poll(&c, t + 2);
    CHECK((vcom_in(&c, 5, t + 2) & 0x20) == 0x20);
    vcom_poll(&c, t + 10);
    CHECK(w.nout == 3 && !memcmp(w.out, "X12", 3));

    /* 115,200 8N1, FIFOs on: 11.25 characters a tick; 17 written at once go in two ticks. */
    fresh(&w);
    t = 9000;
    vcom_init(&c, &paced_ops, &w, on_irq, 0, t);
    divisor(&c, 1, 0x03, t);
    vcom_out(&c, 2, 0x07, t);
    for (i = 0; i < 17; i++)
        vcom_out(&c, 0, (u8)i, t);
    CHECK(c.txn == 17 && c.overruns == 0);
    vcom_poll(&c, t + 1);
    CHECK(w.nout == 11);
    vcom_poll(&c, t + 2);
    CHECK(w.nout == 17 && (vcom_in(&c, 5, t + 2) & 0x60) == 0x60);
    /* A back end that is full holds the line: nothing lost, the rest goes when it has room. */
    w.room = 0;
    for (i = 0; i < 5; i++)
        vcom_out(&c, 0, (u8)(100 + i), t + 3);
    vcom_poll(&c, t + 10);
    CHECK(w.nout == 17 && c.txn == 5);
    w.room = ~0u;
    vcom_poll(&c, t + 11);
    CHECK(w.nout == 22 && w.out[21] == 104);

    /* THRE interrupts: none without OUT2; asked for with ETBEI, told at once (an edge), IIR's reading ends it;
       an ISR's loop (IIR, a byte, IIR...) fills the FIFO; when it has gone out, another edge. */
    fresh(&w);
    t = 20000;
    vcom_init(&c, &paced_ops, &w, on_irq, 0, t);
    divisor(&c, 1, 0x03, t);
    vcom_out(&c, 2, 0x07, t);
    edges = 0;
    vcom_out(&c, 1, 0x02, t);
    CHECK(edges == 0);                          /* (OUT2 off) */
    CHECK(vcom_in(&c, 2, t) == 0xC2);           /* (waiting all the same; read: told) */
    CHECK(vcom_in(&c, 2, t) == 0xC1);
    vcom_out(&c, 1, 0x00, t);
    vcom_out(&c, 4, 0x0B, t);                   /* DTR RTS OUT2 */
    CHECK(w.mcr == 0x03);
    vcom_out(&c, 1, 0x02, t);
    CHECK(edges == 1);
    for (i = 0; i < 20 && vcom_in(&c, 2, t) == 0xC2; i++)
        vcom_out(&c, 0, (u8)i, t);
    CHECK(i == 2);                              /* (the first byte to the shift register: told again; the second waits) */
    CHECK(edges == 2);                          /* (the chip's: THRE rising again inside the ISR is another edge) */
    for (i = 0; i < 15; i++)
        vcom_out(&c, 0, (u8)i, t);              /* (a FIFO's worth, as drivers write after one THRE) */
    CHECK(vcom_in(&c, 2, t) == 0xC1 && c.txn == 17);
    vcom_poll(&c, t + 1);
    CHECK(edges == 2);
    vcom_poll(&c, t + 2);
    CHECK(edges == 3 && vcom_in(&c, 2, t + 2) == 0xC2);

    /* Receiving at 115,200, trigger 8: 11 a tick taken from the back end, the interrupt at 8 or more; the rest
       stays with the back end until the FIFO has room. */
    fresh(&w);
    t = 30000;
    for (i = 0; i < 40; i++)
        w.in[i] = (u8)('A' + i % 26);
    w.inn = 40;
    vcom_init(&c, &paced_ops, &w, on_irq, 0, t);
    divisor(&c, 1, 0x03, t);
    vcom_out(&c, 2, 0x87, t);
    vcom_out(&c, 4, 0x08, t);
    vcom_out(&c, 1, 0x01, t);
    edges = 0;
    vcom_poll(&c, t + 1);
    CHECK(c.rxn == 11 && edges == 1);
    CHECK(vcom_in(&c, 2, t + 1) == 0xC4);
    vcom_poll(&c, t + 3);
    CHECK(c.rxn == 16 && w.inh == 16);          /* (no overrun: the back end keeps the rest) */
    for (i = 0; i < 16; i++)
        CHECK(vcom_in(&c, 0, t + 3) == (u8)('A' + i % 26));
    CHECK(vcom_in(&c, 2, t + 3) == 0xC1 && c.overruns == 0);
    vcom_poll(&c, t + 6);
    while (vcom_in(&c, 5, t + 6) & 1)
        vcom_in(&c, 0, t + 6);
    vcom_poll(&c, t + 9);
    CHECK(c.rxn == 7 && w.inh == 40);           /* (the last 7 of the 40) */
    for (i = 0; i < 5; i++)
        vcom_in(&c, 0, t + 9);
    /* Two left under the trigger: the time-out (4 characters' time, a tick at least) tells them. */
    CHECK(vcom_in(&c, 2, t + 9) == 0xC1);
    vcom_poll(&c, t + 10);
    CHECK(vcom_in(&c, 2, t + 10) == 0xCC);
    vcom_in(&c, 0, t + 10);
    vcom_in(&c, 0, t + 10);
    CHECK(vcom_in(&c, 2, t + 10) == 0xC1);

    /* Line status: the back end's framing error and break, with ELSI an interrupt (the highest), LSR's reading
       clears them; LCR's break bit to the back end. */
    w.err = 0x18;
    edges = 0;
    vcom_out(&c, 1, 0x05, t + 11);
    CHECK(edges == 1 && vcom_in(&c, 2, t + 11) == 0xC6);
    v = vcom_in(&c, 5, t + 11);
    CHECK((v & 0x9E) == 0x98);
    CHECK((vcom_in(&c, 5, t + 11) & 0x1E) == 0 && vcom_in(&c, 2, t + 11) == 0xC1);
    vcom_out(&c, 3, 0x43, t + 11);
    CHECK(w.brk == 1);
    vcom_out(&c, 3, 0x03, t + 11);
    CHECK(w.brk == 0);

    /* Modem status: CTS dropping and DCD rising, deltas until MSR is read, an interrupt with EDSSI. */
    edges = 0;
    vcom_out(&c, 1, 0x08, t + 12);
    w.msr = 0xA0;                               /* DCD DSR, CTS off */
    vcom_poll(&c, t + 12);
    CHECK(edges == 1 && vcom_in(&c, 2, t + 12) == 0xC0);
    CHECK(vcom_in(&c, 6, t + 12) == 0xA1);
    CHECK(vcom_in(&c, 6, t + 12) == 0xA0 && vcom_in(&c, 2, t + 12) == 0xC1);
    w.msr = 0xF0;                               /* RI on, then off: TERI on its trailing edge only */
    vcom_poll(&c, t + 13);
    CHECK((vcom_in(&c, 6, t + 13) & 0x0F) == 0x01);
    w.msr = 0xB0;
    vcom_poll(&c, t + 14);
    CHECK((vcom_in(&c, 6, t + 14) & 0x0F) == 0x04);

    /* A back end's own speed (an adapter whose nearest isn't the one asked): asked 19200, paced at its own. */
    fresh(&w);
    w.got = 57600;
    vcom_init(&c, &paced_ops, &w, on_irq, 0, t);
    divisor(&c, 6, 0x03, t);
    CHECK(w.asked == 19200 && vcom_baud(&c) == 57600);
    CHECK(vcom_in(&c, 0, t) == 0 && (vcom_in(&c, 3, t) & 0x80) == 0);
    vcom_out(&c, 3, 0x83, t);
    CHECK(vcom_in(&c, 0, t) == 6);              /* (the divisor reads back as written) */
    vcom_out(&c, 3, 0x03, t);

    /* An overrun: loopback with the FIFOs off, two bytes and no reading. */
    fresh(&w);
    vcom_init(&c, &paced_ops, &w, on_irq, 0, t);
    divisor(&c, 1, 0x03, t);
    vcom_out(&c, 4, 0x10, t);
    vcom_out(&c, 0, 1, t);
    vcom_poll(&c, t + 1);
    vcom_out(&c, 0, 2, t + 1);
    vcom_poll(&c, t + 2);
    v = vcom_in(&c, 5, t + 2);
    CHECK((v & 0x03) == 0x03 && c.overruns == 1);
    CHECK(vcom_in(&c, 0, t + 2) == 1);

    /* A null-modem pair at 9600: what one sends the other reads; RTS and DTR are the other's CTS, DSR and DCD. */
    fresh(&w);
    fresh(&w2);
    vcom_pipe_join(&pa, &pb);
    t = 50000;
    vcom_init(&c, &vcom_pipe_ops, &pa, on_irq, 0, t);
    vcom_init(&d, &vcom_pipe_ops, &pb, on_irq, 0, t);
    divisor(&c, 12, 0x03, t);
    divisor(&d, 12, 0x03, t);
    vcom_out(&c, 2, 0x07, t);
    vcom_out(&d, 2, 0x07, t);
    CHECK((vcom_in(&d, 6, t) & 0xF0) == 0);
    vcom_out(&c, 4, 0x03, t);
    CHECK((vcom_in(&d, 6, t) & 0xFB) == 0xBB);  /* (CTS DSR DCD on, each a change) */
    for (i = 0; i < 5; i++)
        vcom_out(&c, 0, (u8)"HELLO"[i], t);
    for (i = 1; i <= 8; i++) {
        vcom_poll(&c, t + (u32)i);
        vcom_poll(&d, t + (u32)i);
    }
    {
        char got[8] = {0};
        for (i = 0; i < 7 && (vcom_in(&d, 5, t + 8) & 1); i++)
            got[i] = (char)vcom_in(&d, 0, t + 8);
        CHECK(!strcmp(got, "HELLO"));
    }
    CHECK(c.txc == 5 && d.rxc == 5);

    /* A program setting its speed (LCR 80h, the divisor, its frame) tells the back end once, when the latch closes,
       not at each step (a USB adapter's PL2303 spoiled the next byte after such changes: bench A, 2026-12-08); the
       speed and frame the line was opened with (9600 8N1), nothing; a new divisor, once; the same again, nothing;
       a new frame alone, once. */
    fresh(&w);
    vcom_init(&c, &paced_ops, &w, on_irq, 0, t);
    divisor(&c, 12, 0x03, t);                   /* (9600 8N1: as the back end opened the line, nothing to tell) */
    CHECK(w.sets == 0);
    divisor(&c, 1, 0x03, t);
    CHECK(w.sets == 1 && w.asked == 115200 && w.asked_lcr == 0x03);
    divisor(&c, 1, 0x03, t);
    CHECK(w.sets == 1);
    vcom_out(&c, 3, 0x07, t);
    CHECK(w.sets == 2 && w.asked_lcr == 0x07);

    printf("vcom_test: %s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
