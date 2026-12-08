/* USB RS232 adapters (U9: docs/v1/usb-plan.md): what each chip is asked and what its packets hold, plain C so that
 * tests/host/usbser_test.c runs it. The adapter's line itself (its rings, its pipes, its requests sent) is
 * kernel/drv/usbline.c's and uhci.c's, which has the controllers. FTDI (QEMU's usb-serial is an FT232) and the
 * PL2303 are proven on a PC; CH340, CP210x and CDC-ACM are built from their makers' and USB's documents, not yet
 * proven on one (the owner's choice, 2026-12-08: "Build them, test later"). */
#ifndef K_USBSER_H
#define K_USBSER_H
#include "types.h"

enum { USBSER_NONE, USBSER_FTDI, USBSER_PL2303, USBSER_CH340, USBSER_CP210X, USBSER_ACM };

/* The kind of adapter a device is, by its IDs (0: none this driver knows) */
int usbser_kind(u16 vendor, u16 product);
/* ... or by its first interface's class: CDC's Abstract Control Model (02h/02h), any maker's, but for protocol FFh
   (RNDIS: a network adapter) (0: not one) */
int usbser_kind_class(u8 iclass, u8 isub, u8 iproto);
const char *usbser_is(int kind);                /* "serial-ftdi" ... (glos usb's is=) */

/* A control request to the adapter: its setup packet, and its data stage's bytes (as many as setup's wLength, 8 at
   most): sent for a request out, room for the answer (not looked at) for one in. */
struct usbser_req {
    u8 setup[8];
    u8 data[16];                        /* (16: the CP210x's SET_FLOW) */
};

/* The line as asked: speed, the frame (bits 5-8; parity UART_PARITY_ and mark 3, space 4; stop 1 or 2), flow
   (UART_FLOW_), the lines out (DTR, RTS), a break held. */
struct usbser_cfg {
    u32 baud, bits, parity, stop, flow;
    int dtr, rts, brk;
    int variant;                        /* (the chip's own: a PL2303 HX 1, an older one 0, by its control packet size) */
    int iface;                          /* its interface's number (the requests' wIndex: CDC's, the CP210x's) */
};

/* The CH340's divisor for baud (48 MHz over a prescaler of 1, 8, 64 or 512, halved or not, and a divisor of 2 to
   255: the nearest): the value for its registers 12h and 13h (WRITE_REG's index); the speed it gives (0: none). */
u32 ch340_divisor(u32 baud, u16 *index);

/* FTDI's divisor for baud (an FT232B or R: 3 MHz over n + k/8, FTDI's AN232B-05): SET_BAUD's value and index; the
   speed it gives (0: none within reach, 184 to 3,000,000) */
u32 ftdi_divisor(u32 baud, u16 *value, u16 *index);

/* The requests that set the line as cfg asks, into r (max of them): its speed, frame, flow and lines (and, with
   open, its start: FTDI's reset and short latency, the PL2303's vendor sequence). How many; 0 if the chip can't (a
   speed out of reach, a frame it hasn't, too little room: 16 are always enough). *got: the speed it gives. */
u32 usbser_reqs(int kind, const struct usbser_cfg *cfg, int open, struct usbser_req *r, u32 max, u32 *got);

/* A packet in (len bytes, the endpoint's packets maxp each): its data bytes into out (as many as len at most), how
   many; the far side's lines into *lines (UART_LINE_CTS, DSR, DCD, RI) where the packet says them (left else); the
   line's errors seen into *errs (OE 02h, PE 04h, FE 08h, BI 10h, or'ed in: LSR's bits). */
u32 usbser_in(int kind, const u8 *p, u32 len, u32 maxp, u8 *out, u32 *lines, u8 *errs);

/* (the PL2303's) Whether the chip tells its line's state on an interrupt IN of its own (1), not in its data. And
   such a packet (len bytes): the far side's lines into *lines (CTS, DSR, DCD, RI, as usbser_in's),
   its errors into *errs (as usbser_in's). 0, or -1 a packet that isn't one. */
int usbser_notifies(int kind);
int usbser_notify(int kind, const u8 *p, u32 len, u32 *lines, u8 *errs);
/* How many bytes such a notification is, from its first len bytes (a CDC notification's header says: 8 and its
   wLength; it may come in two packets where the endpoint's are 8 bytes) */
u32 usbser_notify_len(int kind, const u8 *p, u32 len);

/* (the CP210x's: no interrupt IN) Whether its lines are asked for by a request now and then (1): the request into r;
   and its answer (len bytes) as the far side's lines. */
int usbser_polls(int kind, const struct usbser_cfg *cfg, struct usbser_req *r);
void usbser_polled(int kind, const u8 *data, u32 len, u32 *lines);
/* The far side's lines to start with, before the chip has said (CDC has no CTS: on, so that a program waiting for it
   sends) */
u32 usbser_lines0(int kind);

#endif
