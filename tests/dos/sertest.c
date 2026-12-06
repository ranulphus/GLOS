/* SERTEST (usb-plan.md U9, 2026-12-06): a DOS program's serial ports in a GLOS machine, COM3 (3E8h, IRQ 4) and
 * COM4 (2E8h, IRQ 3) joined by a null-modem cable (`glos com pair on` before the machine starts). As a terminal
 * program or a file transfer would use them:
 *
 *   probe   each a 16550A (scratch register, FIFOs); COM3's loopback brings its byte back, MSR from MCR
 *   modem   COM3's DTR and RTS are COM4's DSR, DCD and CTS
 *   poll    1000 bytes COM3 to COM4 at 9600 baud by polling LSR: about a second (19 ticks), not at once
 *   irq     4096 bytes each way at 115,200 baud by interrupts (THRE on the sender, receive and its time-out on
 *           the receiver, FIFOs, a handler per line): whole and in order, in about a third of a second
 *   int14   the BIOS's calls: 9600 8N1 set, "INT14" sent on COM3 and received on COM4, the status, and a
 *           receive with nothing coming timed out (about a second)
 *
 * Lines "SERTEST name ... ok|BAD", then "SERTEST end bad=N"; the exit code is N. */
#include <conio.h>
#include <dos.h>
#include <stdio.h>
#include <string.h>

#define C3 0x3E8
#define C4 0x2E8
#define N 4096u

static unsigned char txbuf[N], rxbuf[N];
static volatile unsigned txi, rxi, irq3, irq4, lost;
static void (__interrupt __far *old0b)(void);
static void (__interrupt __far *old0c)(void);
static int bad;

static unsigned long ticks(void) { return *(volatile unsigned long __far *)MK_FP(0x40, 0x6C); }

static char what[80];

static void say(const char *name, int ok)
{
    printf("SERTEST %s %s %s\n", name, what, ok ? "ok" : "BAD");
    if (!ok)
        bad++;
}

/* A port's interrupts: whatever IIR says, until it says none. A sender's THRE: up to 16 more bytes (its FIFO),
   and THRE off when all have gone; a receiver's data or time-out: every byte LSR says is there. */
static void service(unsigned base)
{
    unsigned char iir;
    int k, guard = 0;
    while (!((iir = (unsigned char)inp(base + 2)) & 1) && ++guard < 64) {
        switch (iir & 0x0E) {
        case 0x02:
            for (k = 0; k < 16 && txi < N; k++)
                outp(base, txbuf[txi++]);
            if (txi >= N)
                outp(base + 1, inp(base + 1) & ~2);
            break;
        case 0x04:
        case 0x0C:
            while (inp(base + 5) & 1) {
                unsigned char b = (unsigned char)inp(base);
                if (rxi < N)
                    rxbuf[rxi++] = b;
                else
                    lost++;
            }
            break;
        case 0x06:
            inp(base + 5);
            break;
        default:
            inp(base + 6);
            break;
        }
    }
}

static void __interrupt __far isr0c(void) { irq4++; service(C3); outp(0x20, 0x20); }
static void __interrupt __far isr0b(void) { irq3++; service(C4); outp(0x20, 0x20); }

static unsigned bios14(unsigned ax, unsigned port)
{
    union REGS r;
    r.w.ax = ax;
    r.w.dx = port;
    int86(0x14, &r, &r);
    return r.w.ax;
}

static void int14(void)
{
    static const char msg[] = "INT14";
    char got[8];
    unsigned i, a, s3, s4, st, sent = 0, recv = 0;
    unsigned long t0, t;
    s3 = bios14(0x00E3, 2);                     /* 9600, no parity, 1 stop bit, 8 bits */
    s4 = bios14(0x00E3, 3);
    for (i = 0; i < 5; i++)
        if (!((a = bios14(0x0100 | (unsigned char)msg[i], 2)) & 0x8000))
            sent++;
    for (i = 0; i < 5; i++)
        if (!((a = bios14(0x0200, 3)) & 0x8000))
            got[recv++] = (char)(a & 0xFF);
    got[recv] = 0;
    st = bios14(0x0300, 3);
    t0 = ticks();
    a = bios14(0x0200, 3);                      /* (nothing sent: its time-out) */
    t = ticks() - t0;
    sprintf(what, "init=%04x/%04x sent=%u got=%s status=%04x timeout=%04x ticks=%lu", s3, s4, sent, got, st, a, t);
    say("int14", (s3 & 0x6000) == 0x6000 && sent == 5 && !strcmp(got, msg) && (st & 0x30) == 0x30
        && (a & 0x8000) && t >= 12 && t <= 40);
}

static void setup(unsigned base, unsigned div, unsigned char fcr)
{
    outp(base + 1, 0);
    outp(base + 3, 0x80);
    outp(base, div & 0xFF);
    outp(base + 1, div >> 8);
    outp(base + 3, 0x03);
    outp(base + 2, fcr);
    outp(base + 4, 0x0B);                       /* DTR, RTS, OUT2 */
    inp(base + 5);
    inp(base + 6);
    while (inp(base + 5) & 1)
        inp(base);
    inp(base + 2);
}

static int probe(unsigned base)
{
    outp(base + 7, 0xA5);
    if (inp(base + 7) != 0xA5)
        return 0;
    outp(base + 2, 0xC7);
    return (inp(base + 2) & 0xC0) == 0xC0 ? 2 : 1;
}

static void run_irq(unsigned from, unsigned to, const char *name)
{
    unsigned long t0, t;
    unsigned i;
    for (i = 0; i < N; i++)
        txbuf[i] = (unsigned char)(i * 7 + (i >> 8) + (from == C3 ? 0 : 0x55));
    memset(rxbuf, 0, N);
    txi = rxi = lost = irq3 = irq4 = 0;
    setup(from, 1, 0x87);                       /* 115,200, FIFOs, receive trigger 8 */
    setup(to, 1, 0x87);
    outp(to + 1, 0x01);
    t0 = ticks();
    outp(from + 1, 0x02);                       /* (THRE told at once: the handler starts it) */
    while (rxi < N && ticks() - t0 < 182)
        ;
    t = ticks() - t0;
    outp(from + 1, 0);
    outp(to + 1, 0);
    i = rxi;
    sprintf(what, "bytes=%u ticks=%lu irqs=%u", i, t, irq3 + irq4);
    say(name, i == N && !memcmp(txbuf, rxbuf, N) && !lost && t >= 3 && t <= 60);
}

int main(void)
{
    unsigned long t0, t;
    unsigned i, got, mask;
    int p3, p4, ok;
    unsigned char b;

    p3 = probe(C3);
    p4 = probe(C4);
    outp(C3 + 4, 0x10);                         /* COM3 in loopback */
    setup(C3, 1, 0x07);
    outp(C3 + 4, 0x10);
    outp(C3, 0x5A);
    t0 = ticks();
    while (!(inp(C3 + 5) & 1) && ticks() - t0 < 18)
        ;
    b = (unsigned char)inp(C3);
    outp(C3 + 4, 0x1F);
    ok = (inp(C3 + 6) & 0xF0) == 0xF0;
    outp(C3 + 4, 0x10);
    ok = ok && (inp(C3 + 6) & 0xF0) == 0x00;
    sprintf(what, "com3=%d com4=%d loop=%02x", p3, p4, b);
    say("probe", p3 == 2 && p4 == 2 && b == 0x5A && ok);

    setup(C3, 12, 0x07);
    setup(C4, 12, 0x07);
    outp(C3 + 4, 0x03);
    t = inp(C4 + 6) & 0xF0;
    outp(C3 + 4, 0x00);
    got = inp(C4 + 6) & 0xF0;
    sprintf(what, "on=%02lx off=%02x", t, got);
    say("modem", t == 0xB0 && got == 0x00);

    setup(C3, 12, 0x07);                        /* 9600 */
    setup(C4, 12, 0x07);
    got = 0;
    t0 = ticks();
    for (i = 0; i < 1000u && ticks() - t0 < 182; ) {
        if (inp(C3 + 5) & 0x20)
            outp(C3, (unsigned char)i), i++;
        while (inp(C4 + 5) & 1)
            rxbuf[got < N ? got++ : got] = (unsigned char)inp(C4);
    }
    while (got < 1000u && ticks() - t0 < 182)
        while (inp(C4 + 5) & 1)
            rxbuf[got < N ? got++ : got] = (unsigned char)inp(C4);
    t = ticks() - t0;
    for (ok = 1, i = 0; i < got && i < 1000u; i++)
        if (rxbuf[i] != (unsigned char)i)
            ok = 0;
    sprintf(what, "bytes=%u ticks=%lu", got, t);
    say("poll", got == 1000u && ok && t >= 15 && t <= 40);

    old0b = _dos_getvect(0x0B);
    old0c = _dos_getvect(0x0C);
    _dos_setvect(0x0B, isr0b);
    _dos_setvect(0x0C, isr0c);
    mask = inp(0x21);
    outp(0x21, mask & ~0x18);                   /* IRQ 3 and 4 */
    _enable();
    run_irq(C3, C4, "irq34");
    run_irq(C4, C3, "irq43");
    outp(0x21, mask);
    int14();
    outp(C3 + 4, 0);
    outp(C4 + 4, 0);
    _dos_setvect(0x0B, old0b);
    _dos_setvect(0x0C, old0c);
    printf("SERTEST end bad=%d\n", bad);
    return bad;
}
