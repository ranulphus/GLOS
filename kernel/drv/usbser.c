/* USB RS232 adapters' requests and packets (usbser.h). FTDI from its application notes: AN232B-05 (baud rates)
 * and the FT232 data sheets (the SIO requests, each IN packet's two status bytes). */
#include "usbser.h"
#include "uart.h"

static const struct {
    u16 vendor, product;
    u8 kind;
} ids[] = {
    { 0x0403, 0x6001, USBSER_FTDI },            /* FT232B, FT232R (QEMU's usb-serial) */
    { 0x0403, 0x6015, USBSER_FTDI },            /* FT230X, FT231X */
    { 0x067B, 0x2303, USBSER_PL2303 },
    { 0x067B, 0x23A3, USBSER_PL2303 },
    { 0x1A86, 0x7523, USBSER_CH340 },
    { 0x1A86, 0x5523, USBSER_CH340 },
    { 0x10C4, 0xEA60, USBSER_CP210X },
};

int usbser_kind(u16 vendor, u16 product)
{
    u32 i;

    for (i = 0; i < sizeof ids / sizeof ids[0]; i++)
        if (ids[i].vendor == vendor && ids[i].product == product)
            return ids[i].kind == USBSER_FTDI || (ids[i].kind == USBSER_PL2303 && product == 0x2303) ? ids[i].kind
                   : USBSER_NONE;               /* (the others next; the PL2303's 23A3, HXN, has requests of its own) */
    return USBSER_NONE;
}

const char *usbser_is(int kind)
{
    switch (kind) {
    case USBSER_FTDI: return "serial-ftdi";
    case USBSER_PL2303: return "serial-pl2303";
    case USBSER_CH340: return "serial-ch340";
    case USBSER_CP210X: return "serial-cp210x";
    case USBSER_ACM: return "serial-acm";
    }
    return "serial";
}

/* ---- FTDI */

#define SIO_RESET     0
#define SIO_MODEM     1
#define SIO_FLOW      2
#define SIO_BAUD      3
#define SIO_DATA      4
#define SIO_LATENCY   9

/* AN232B-05: the eighths of a sub-integer divisor as the chip has them (bits 14-15 of the value, bit 16 the index's
   bit 0): 0, 1/8 3, 2/8 2, 3/8 4, 4/8 1, 5/8 5, 6/8 6, 7/8 7. */
static const u8 eighths[8] = { 0, 3, 2, 4, 1, 5, 6, 7 };

u32 ftdi_divisor(u32 baud, u16 *value, u16 *index)
{
    u32 n8, code;

    if (baud < 184 || baud > 3000000)
        return 0;
    n8 = (24000000u + baud / 2) / baud;         /* (3 MHz over n + k/8: 24 MHz over 8n + k) */
    if (n8 > 0x3FFFu * 8 + 7)
        return 0;
    if (n8 < 16)                                /* (below 2 only 1 and 1.5 are had, 3 and 2 MBaud: the nearest of
                                                   those and 2, 1.5 MBaud) */
        n8 = n8 <= 9 ? 8 : n8 <= 13 ? 12 : 16;
    if (n8 == 8 || n8 == 12) {                  /* (the special values: 0 is 3 MBaud, 1 is 2) */
        *value = n8 == 8 ? 0 : 1;
        *index = 0;
        return n8 == 8 ? 3000000u : 2000000u;
    }
    code = eighths[n8 & 7];
    *value = (u16)((n8 >> 3) | (code & 3) << 14);
    *index = (u16)(code >> 2);
    return (24000000u + n8 / 2) / n8;
}

static void req_t(struct usbser_req *r, u8 type, u8 request, u16 value, u16 index, u16 len)
{
    u32 k;

    r->setup[0] = type;
    r->setup[1] = request;
    r->setup[2] = (u8)value, r->setup[3] = (u8)(value >> 8);
    r->setup[4] = (u8)index, r->setup[5] = (u8)(index >> 8);
    r->setup[6] = (u8)len, r->setup[7] = (u8)(len >> 8);
    for (k = 0; k < sizeof r->data; k++)
        r->data[k] = 0;
}

static void req(struct usbser_req *r, u8 request, u16 value, u16 index)
{
    req_t(r, 0x40, request, value, index, 0);  /* (out, vendor, the device; no data) */
}

static u32 ftdi_reqs(const struct usbser_cfg *c, int open, struct usbser_req *r, u32 max, u32 *got)
{
    u16 value, index;
    u32 n = 0, parity;
    u16 flow;

    if (max < 7 || c->bits < 7 || c->bits > 8 || (c->stop != 1 && c->stop != 2) || c->parity > 4
        || !(*got = ftdi_divisor(c->baud, &value, &index)))
        return 0;
    if (open) {
        req(&r[n++], SIO_RESET, 0, 0);          /* (the chip's state, and both its buffers emptied) */
        req(&r[n++], SIO_LATENCY, 2, 0);        /* (a short packet out after 2 ms, not the 16 it starts with) */
    }
    req(&r[n++], SIO_BAUD, value, index);
    parity = c->parity == UART_PARITY_ODD ? 1 : c->parity == UART_PARITY_EVEN ? 2 : c->parity;    /* (3 mark, 4 space) */
    req(&r[n++], SIO_DATA, (u16)(c->bits | parity << 8 | (c->stop == 2 ? 2u : 0u) << 11 | (c->brk ? 1u << 14 : 0)), 0);
    flow = c->flow == UART_FLOW_RTS ? 0x0100 : c->flow == UART_FLOW_XON ? 0x0400 : 0;
    req(&r[n++], SIO_FLOW, c->flow == UART_FLOW_XON ? 0x1311 : 0, flow);    /* (XON 11h, XOFF 13h) */
    req(&r[n++], SIO_MODEM, (u16)(0x0300 | (c->dtr ? 1 : 0) | (c->rts ? 2 : 0)), 0);
    return n;
}

/* ---- Prolific PL2303 (H, HX): CDC's line coding and line state requests on its interface, and its vendor
   registers (01h: read with 0C0h, written with 40h, the value in wValue, the data in wIndex). Its data are plain
   bytes; its modem lines come on an interrupt pipe of their own (not read yet: the far side's lines say nothing). */

#define PL_VREAD(r, v) req_t(r, 0xC0, 0x01, v, 0, 1)
#define PL_VWRITE(r, v, d) req_t(r, 0x40, 0x01, v, d, 0)

static u32 pl2303_reqs(const struct usbser_cfg *c, int open, struct usbser_req *r, u32 max, u32 *got)
{
    u32 n = 0, b = c->baud;

    if (max < 16 || c->bits < 5 || c->bits > 8 || (c->stop != 1 && c->stop != 2) || c->parity > 4 || b < 75
        || b > 1228800)
        return 0;
    if (open) {                                 /* (the chip's start, as Prolific's own drivers go through it) */
        PL_VREAD(&r[n++], 0x8484);
        PL_VWRITE(&r[n++], 0x0404, 0);
        PL_VREAD(&r[n++], 0x8484);
        PL_VREAD(&r[n++], 0x8383);
        PL_VREAD(&r[n++], 0x8484);
        PL_VWRITE(&r[n++], 0x0404, 1);
        PL_VREAD(&r[n++], 0x8484);
        PL_VREAD(&r[n++], 0x8383);
        PL_VWRITE(&r[n++], 0, 1);
        PL_VWRITE(&r[n++], 1, 0);
        PL_VWRITE(&r[n++], 2, c->variant ? 0x44 : 0x24);
    }
    req_t(&r[n], 0x21, 0x20, 0, 0, 7);          /* SET_LINE_CODING: the speed, the stop bits, the parity, the bits */
    r[n].data[0] = (u8)b, r[n].data[1] = (u8)(b >> 8), r[n].data[2] = (u8)(b >> 16), r[n].data[3] = (u8)(b >> 24);
    r[n].data[4] = c->stop == 2 ? 2 : 0;
    r[n].data[5] = (u8)(c->parity == UART_PARITY_ODD ? 1 : c->parity == UART_PARITY_EVEN ? 2 : c->parity);
    r[n].data[6] = (u8)c->bits;
    n++;
    PL_VWRITE(&r[n++], 0, c->flow == UART_FLOW_RTS ? (c->variant ? 0x61 : 0x41) : 0);  /* (its flow control) */
    req_t(&r[n++], 0x21, 0x22, (u16)((c->dtr ? 1 : 0) | (c->rts ? 2 : 0)), 0, 0);      /* SET_CONTROL_LINE_STATE */
    req_t(&r[n++], 0x21, 0x23, c->brk ? 0xFFFF : 0, 0, 0);                             /* SEND_BREAK: on, off */
    *got = b;                                   /* (its divisor reaches any speed in reach closely enough) */
    return n;
}

u32 usbser_reqs(int kind, const struct usbser_cfg *cfg, int open, struct usbser_req *r, u32 max, u32 *got)
{
    *got = 0;
    if (kind == USBSER_FTDI)
        return ftdi_reqs(cfg, open, r, max, got);
    if (kind == USBSER_PL2303)
        return pl2303_reqs(cfg, open, r, max, got);
    return 0;
}

/* Each FTDI packet (maxp bytes, the last perhaps short) starts with two bytes: the modem's status (CTS 10h, DSR 20h,
   RI 40h, DCD 80h) and the line's (OE 02h, PE 04h, FE 08h, BI 10h); a packet of those alone is the chip's word that
   nothing came (every latency period). */
static u32 ftdi_in(const u8 *p, u32 len, u32 maxp, u8 *out, u32 *lines, u8 *errs)
{
    u32 at = 0, n = 0, k;

    if (!maxp)
        maxp = 64;
    while (at + 2 <= len) {
        u32 end = len - at < maxp ? len : at + maxp;
        u8 m = p[at], l = p[at + 1];

        *lines = (m & 0x10 ? UART_LINE_CTS : 0) | (m & 0x20 ? UART_LINE_DSR : 0) | (m & 0x40 ? UART_LINE_RI : 0)
                 | (m & 0x80 ? UART_LINE_DCD : 0);
        *errs |= l & 0x1E;
        for (k = at + 2; k < end; k++)
            out[n++] = p[k];
        at = end;
    }
    return n;
}

int usbser_notifies(int kind) { return kind == USBSER_PL2303; }

/* The PL2303's interrupt IN (Prolific's, as Linux's pl2303.c reads it: a CDC SERIAL_STATE of 10 bytes, its state
   at byte 8): 01h DCD, 02h DSR, 04h a break, 08h RI, 10h a framing error, 20h parity, 40h an overrun, 80h CTS. */
int usbser_notify(int kind, const u8 *p, u32 len, u32 *lines, u8 *errs)
{
    u8 st;

    if (kind != USBSER_PL2303 || len < 9)
        return -1;
    st = p[8];
    *lines = (st & 0x80 ? UART_LINE_CTS : 0) | (st & 0x02 ? UART_LINE_DSR : 0) | (st & 0x01 ? UART_LINE_DCD : 0)
             | (st & 0x08 ? UART_LINE_RI : 0);
    *errs |= (u8)((st & 0x40 ? 0x02 : 0) | (st & 0x20 ? 0x04 : 0) | (st & 0x10 ? 0x08 : 0) | (st & 0x04 ? 0x10 : 0));
    return 0;
}

u32 usbser_in(int kind, const u8 *p, u32 len, u32 maxp, u8 *out, u32 *lines, u8 *errs)
{
    u32 k;

    if (kind == USBSER_FTDI)
        return ftdi_in(p, len, maxp, out, lines, errs);
    for (k = 0; k < len; k++)
        out[k] = p[k];
    return len;
}
