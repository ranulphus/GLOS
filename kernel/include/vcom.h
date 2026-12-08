/* A DOS program's serial port: a virtual 16550A (usb-plan.md U9). Pure state and no I/O, so tests/host/vcom_test.c
 * runs it on the host: what the program writes goes to a back end (GLOS's log, the other port of a null-modem
 * pair, a USB adapter's line), and what comes from the back end is read from its FIFO, at the speed the program set.
 *
 * The registers are the 16550A's: RBR/THR, IER, IIR/FCR, LCR, MCR (loopback too), LSR, MSR, SCR and the divisor
 * latch. Its interrupt is a level the program's PIC sees as an edge each time it rises (irq()), while OUT2 lets it
 * out, as on a PC's card. Time is GLOS's ticks (1024 a second); a back end that is paced (a real wire's) takes a
 * byte a character's time, so a program polling for "transmitter empty" waits as long as on a real port. */
#ifndef K_VCOM_H
#define K_VCOM_H
#include "types.h"

#define VCOM_FIFO 16u

/* The back end: every call non-blocking and fine with interrupts off (the VM's trap makes them). A back end that
   can tell when bytes have come or room has freed (a USB adapter's line) calls the wake its owner gave it when it
   was opened, and the owner calls vcom_poll; vcom itself polls only at the program's accesses and the owner's
   ticks. RTS/CTS flow control is the program's, through lines() and modem(), unless the back end says it does
   it itself (hw_flow). Calls a back end has no use for may be 0. */
struct vcom_ops {
    unsigned (*put)(void *ctx, const u8 *b, unsigned n);    /* bytes for the wire: how many it took (0: full) */
    unsigned (*get)(void *ctx, u8 *b, unsigned n);          /* bytes from the wire: up to n of them */
    int (*set)(void *ctx, u32 baud, u8 lcr, u32 *got);      /* the speed and LCR's word, stop and parity bits (0-5):
                                                               0, with the speed it set in *got; -1 if it can't */
    void (*brk)(void *ctx, int on);                         /* LCR bit 6: a break held on the wire */
    void (*lines)(void *ctx, u8 mcr);                       /* DTR (bit 0) and RTS (bit 1) as the program set them */
    u8 (*modem)(void *ctx);                                 /* the wire's CTS 10h, DSR 20h, RI 40h, DCD 80h */
    u8 (*errors)(void *ctx);                                /* OE 02h, PE 04h, FE 08h, BI 10h since the last call */
    int (*tx_empty)(void *ctx);                             /* 1 when its own transmitter has drained (LSR's TEMT) */
    u8 paced;                                               /* 1: bytes go at the speed set; 0: at once (the log's) */
    u8 hw_flow;                                             /* 1: it does RTS/CTS itself (the adapter's chip) */
};

struct vcom {
    u8 ier, lcr, mcr, scr, dll, dlm;
    u8 fifo;                    /* FCR bit 0: the FIFOs on */
    u8 trigger;                 /* the receive FIFO's level for an interrupt: 1, 4, 8 or 14 */
    u8 lsr_err;                 /* OE 02h, PE 04h, FE 08h, BI 10h: until LSR is read */
    u8 msr;                     /* the lines (bits 4-7) and their changes since MSR was read (bits 0-3) */
    u8 thre_ip;                 /* "transmitter empty" owed as an interrupt (IIR read or THR written ends it) */
    u8 level;                   /* the interrupt line as last seen */
    u8 rx[VCOM_FIFO];
    u8 rxh, rxn;                /* the receive FIFO: its first byte, how many */
    u8 tx[VCOM_FIFO + 1];       /* the transmit FIFO with the shift register: tx[txh] is the byte going out */
    u8 txh, txn;
    u32 at;                     /* the tick the clock last ran to */
    u32 baud;                   /* the speed the back end set (0: the divisor's) */
    u32 told_baud;              /* the speed and frame last told the back end (0: none yet), and one owed while the */
    u8 told_lcr, speed_owed;    /* divisor latch is open (a program setting its speed: told once, when it closes) */
    u32 tcredit, rcredit;       /* each way: a 65536th of a byte's time, owed */
    u32 rx_at;                  /* the tick a byte last came or was read: the receive FIFO's time-out */
    const struct vcom_ops *ops;
    void *ctx;
    void (*irq)(void *owner);   /* the line has risen: an edge for the PIC */
    void *owner;
    u32 txc, rxc, overruns;     /* bytes sent, bytes read by the program, bytes lost at a full FIFO */
};

void vcom_init(struct vcom *c, const struct vcom_ops *ops, void *ctx, void (*irq)(void *owner), void *owner, u32 now);
void vcom_out(struct vcom *c, unsigned reg, u8 v, u32 now);    /* reg 0-7: the port's offset from its base */
u8 vcom_in(struct vcom *c, unsigned reg, u32 now);
void vcom_poll(struct vcom *c, u32 now);                        /* the clock: bytes out and in, the interrupt */
u32 vcom_baud(const struct vcom *c);
int vcom_due(const struct vcom *c);                             /* 1 while bytes wait to go or a time-out runs */

/* Two ports joined by a null-modem cable (each one's TxD the other's RxD, RTS to CTS, DTR to DSR and DCD): a
   machine's COM3 and COM4 for a test, or two machines. Each end is a back end's ctx. */
struct vcom_pipe_end {
    u8 ring[256];
    u16 h, n;                   /* the bytes on their way to this end */
    u8 mcr;                     /* this end's DTR and RTS */
    struct vcom_pipe_end *peer;
};
extern const struct vcom_ops vcom_pipe_ops;
void vcom_pipe_join(struct vcom_pipe_end *a, struct vcom_pipe_end *b);

#endif
