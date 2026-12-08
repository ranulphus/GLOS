/* USB RS232 adapters' requests and packets (usbser.h). FTDI from its application notes: AN232B-05 (baud rates)
 * and the FT232 data sheets (the SIO requests, each IN packet's two status bytes). The CP210x from Silicon Labs'
 * AN571 (its interface's requests). CDC-ACM from USB's CDC 1.2 and its PSTN subclass (line coding, line state, the
 * SERIAL_STATE notification). The PL2303 and the CH340 by their behaviour as other systems' drivers show it (a
 * reference only: nothing taken from them but what the chips do). */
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
    { 0x1A86, 0x7523, USBSER_CH340 },           /* CH340 */
    { 0x1A86, 0x5523, USBSER_CH340 },           /* CH341 in its serial mode */
    { 0x1A86, 0x7522, USBSER_CH340 },
    { 0x10C4, 0xEA60, USBSER_CP210X },          /* CP2102, CP2104 ... */
    { 0x10C4, 0xEA70, USBSER_CP210X },          /* CP2105: its first port */
};

int usbser_kind(u16 vendor, u16 product)
{
    u32 i;

    for (i = 0; i < sizeof ids / sizeof ids[0]; i++)
        if (ids[i].vendor == vendor && ids[i].product == product)
            return ids[i].kind == USBSER_PL2303 && product != 0x2303 ? USBSER_NONE : ids[i].kind;
                                                /* (the PL2303's 23A3, HXN, has requests of its own: not yet) */
    return USBSER_NONE;
}

/* (CDC's ACM: its protocol none, AT commands, or another of CDC's; FFh, the maker's own, is RNDIS's: a network
   adapter's, QEMU's usb-net's and a phone's tethering, no serial line) */
int usbser_kind_class(u8 iclass, u8 isub, u8 iproto)
{
    return iclass == 0x02 && isub == 0x02 && iproto != 0xFF ? USBSER_ACM : USBSER_NONE;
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
   bytes; its modem lines come on an interrupt pipe of their own (usbser_notify). */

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

/* ---- WCH CH340 (and the CH341's serial mode): vendor requests to the device; its registers in pairs (WRITE_REG
   9Ah: wValue two registers' numbers, wIndex their two values). 12h the prescaler, 13h the divisor; 18h the frame
   (80h receive on, 40h send on, 08h parity on, 10h/20h its kind: odd 0, even 1, mark 2, space 3; 04h two stop bits;
   the bits less 5); MODEM_CTRL A4h the lines out, active low (DTR 20h, RTS 40h). Its lines in come on an interrupt
   IN (byte 2, active low: CTS 01h, DSR 02h, RI 04h, DCD 08h). No flow control of its own is asked of it here, and
   no break (a register read and written back: not yet). */

#define CH_VERSION  0x5F
#define CH_INIT     0xA1
#define CH_WRITE    0x9A
#define CH_MODEM    0xA4

u32 ch340_divisor(u32 baud, u16 *index)
{
    u32 ps, fact, div, best = 0, best_err = ~0u, clk, rate, err;

    if (baud < 46 || baud > 3000000)
        return 0;
    for (ps = 0; ps < 4; ps++)                  /* (48 MHz over 2^(12 - 3 ps - fact) and the divisor) */
        for (fact = 0; fact < 2; fact++) {
            clk = 48000000u >> (12 - 3 * ps - fact);
            div = (clk + baud / 2) / baud;
            if (div < 2 || div > 255 || (fact && div < 9))
                continue;
            rate = clk / div;
            err = rate > baud ? rate - baud : baud - rate;
            if (err < best_err) {
                best_err = err, best = rate;
                *index = (u16)((256 - div) << 8 | 0x80 | fact << 2 | ps);
            }
        }
    return best_err * 50 <= baud ? best : 0;    /* (within 2%: else none) */
}

static u32 ch340_reqs(const struct usbser_cfg *c, int open, struct usbser_req *r, u32 max, u32 *got)
{
    u32 n = 0;
    u16 index;
    u8 lcr;

    if (max < 5 || c->bits < 5 || c->bits > 8 || (c->stop != 1 && c->stop != 2) || c->parity > 4
        || c->flow != UART_FLOW_NONE || !(*got = ch340_divisor(c->baud, &index)))
        return 0;
    if (open) {
        req_t(&r[n++], 0xC0, CH_VERSION, 0, 0, 2);
        req(&r[n++], CH_INIT, 0, 0);
    }
    req(&r[n++], CH_WRITE, 0x1312, index);
    lcr = (u8)(0xC0 | (c->bits - 5) | (c->stop == 2 ? 0x04 : 0));
    if (c->parity != UART_PARITY_NONE)
        lcr |= (u8)(0x08 | (c->parity == UART_PARITY_ODD ? 0 : c->parity == UART_PARITY_EVEN ? 1 : c->parity == 3 ? 2 : 3)
                           << 4);
    req(&r[n++], CH_WRITE, 0x2518, lcr);
    req(&r[n++], CH_MODEM, (u16)(~((c->dtr ? 0x20 : 0) | (c->rts ? 0x40 : 0)) & 0xFF), 0);
    return n;
}

/* ---- Silicon Labs CP210x (AN571): vendor requests to its interface (41h out, C1h in; wIndex the interface). */

#define CP_IFC_ENABLE   0x00
#define CP_SET_LINE_CTL 0x03
#define CP_SET_BREAK    0x05
#define CP_SET_MHS      0x07
#define CP_GET_MDMSTS   0x08
#define CP_SET_FLOW     0x13
#define CP_SET_CHARS    0x19
#define CP_SET_BAUDRATE 0x1E

static void le32(u8 *p, u32 v) { p[0] = (u8)v, p[1] = (u8)(v >> 8), p[2] = (u8)(v >> 16), p[3] = (u8)(v >> 24); }

static u32 cp210x_reqs(const struct usbser_cfg *c, int open, struct usbser_req *r, u32 max, u32 *got)
{
    u32 n = 0, hs, fr;
    u16 i = (u16)c->iface;

    if (max < 8 || c->bits < 5 || c->bits > 8 || (c->stop != 1 && c->stop != 2) || c->parity > 4 || c->baud < 300
        || c->baud > 921600)
        return 0;
    if (open) {
        req_t(&r[n++], 0x41, CP_IFC_ENABLE, 1, i, 0);
        req_t(&r[n], 0x41, CP_SET_CHARS, 0, i, 6);      /* (EOF, error, break, event: none; XON 11h, XOFF 13h) */
        r[n].data[4] = 0x11, r[n].data[5] = 0x13;
        n++;
    }
    req_t(&r[n], 0x41, CP_SET_BAUDRATE, 0, i, 4);
    le32(r[n].data, c->baud);
    n++;
    req_t(&r[n++], 0x41, CP_SET_LINE_CTL, (u16)((c->stop == 2 ? 2 : 0) | (c->parity == UART_PARITY_ODD ? 1
                                                 : c->parity == UART_PARITY_EVEN ? 2 : c->parity) << 4 | c->bits << 8),
          i, 0);
    /* SET_FLOW's ulControlHandshake (DTR held as asked: 01h on; CTS handshake 08h) and ulFlowReplace (RTS held as
       asked, 40h, or its flow control, 80h; XON and XOFF both ways, 01h and 02h), and the limits for XOFF and XON */
    hs = (c->dtr ? 0x01u : 0) | (c->flow == UART_FLOW_RTS ? 0x08u : 0);
    fr = c->flow == UART_FLOW_RTS ? 0x80u : (c->rts ? 0x40u : 0);
    if (c->flow == UART_FLOW_XON)
        fr |= 0x03;
    req_t(&r[n], 0x41, CP_SET_FLOW, 0, i, 16);
    le32(r[n].data, hs), le32(r[n].data + 4, fr), le32(r[n].data + 8, 128), le32(r[n].data + 12, 128);
    n++;
    req_t(&r[n++], 0x41, CP_SET_BREAK, c->brk ? 1 : 0, i, 0);
    *got = c->baud;                             /* (the chip takes the nearest it has) */
    return n;
}

/* ---- CDC's Abstract Control Model (CDC 1.2, PSTN): class requests to its communication interface. No flow
   control in it: none but none is asked. */

static u32 acm_reqs(const struct usbser_cfg *c, struct usbser_req *r, u32 max, u32 *got)
{
    u32 n = 0, b = c->baud;
    u16 i = (u16)c->iface;

    if (max < 3 || c->bits < 5 || c->bits > 8 || (c->stop != 1 && c->stop != 2) || c->parity > 4 || !b
        || c->flow != UART_FLOW_NONE)
        return 0;
    req_t(&r[n], 0x21, 0x20, 0, i, 7);          /* SET_LINE_CODING */
    le32(r[n].data, b);
    r[n].data[4] = c->stop == 2 ? 2 : 0;
    r[n].data[5] = (u8)(c->parity == UART_PARITY_ODD ? 1 : c->parity == UART_PARITY_EVEN ? 2 : c->parity);
    r[n].data[6] = (u8)c->bits;
    n++;
    req_t(&r[n++], 0x21, 0x22, (u16)((c->dtr ? 1 : 0) | (c->rts ? 2 : 0)), i, 0);    /* SET_CONTROL_LINE_STATE */
    req_t(&r[n++], 0x21, 0x23, c->brk ? 0xFFFF : 0, i, 0);                           /* SEND_BREAK */
    *got = b;
    return n;
}

u32 usbser_reqs(int kind, const struct usbser_cfg *cfg, int open, struct usbser_req *r, u32 max, u32 *got)
{
    *got = 0;
    if (kind == USBSER_FTDI)
        return ftdi_reqs(cfg, open, r, max, got);
    if (kind == USBSER_PL2303)
        return pl2303_reqs(cfg, open, r, max, got);
    if (kind == USBSER_CH340)
        return ch340_reqs(cfg, open, r, max, got);
    if (kind == USBSER_CP210X)
        return cp210x_reqs(cfg, open, r, max, got);
    if (kind == USBSER_ACM)
        return acm_reqs(cfg, r, max, got);
    return 0;
}

int usbser_polls(int kind, const struct usbser_cfg *cfg, struct usbser_req *r)
{
    if (kind != USBSER_CP210X)
        return 0;
    req_t(r, 0xC1, CP_GET_MDMSTS, 0, (u16)cfg->iface, 1);
    return 1;
}

/* GET_MDMSTS's byte: DTR 01h, RTS 02h (this side's), CTS 10h, DSR 20h, RI 40h, DCD 80h */
void usbser_polled(int kind, const u8 *data, u32 len, u32 *lines)
{
    if (kind != USBSER_CP210X || len < 1)
        return;
    *lines = (data[0] & 0x10 ? UART_LINE_CTS : 0) | (data[0] & 0x20 ? UART_LINE_DSR : 0)
             | (data[0] & 0x40 ? UART_LINE_RI : 0) | (data[0] & 0x80 ? UART_LINE_DCD : 0);
}

u32 usbser_lines0(int kind) { return kind == USBSER_ACM ? UART_LINE_CTS : 0; }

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

int usbser_notifies(int kind) { return kind == USBSER_PL2303 || kind == USBSER_CH340 || kind == USBSER_ACM; }

u32 usbser_notify_len(int kind, const u8 *p, u32 len)
{
    u32 w;

    if (kind == USBSER_CH340 || len < 8)
        return kind == USBSER_CH340 ? len : 8;
    w = p[6] | (u32)p[7] << 8;
    return 8 + (w < 8 ? w : 8);
}

/* A CDC SERIAL_STATE (header A1h 20h, then its 2 bytes at 8): 01h DCD, 02h DSR, 04h a break, 08h RI, 10h a framing
   error, 20h parity, 40h an overrun. The PL2303 sends the same on its interrupt IN, and 80h its CTS too; CDC has no
   CTS (left on). The CH340's: its byte 2, active low (CTS 01h, DSR 02h, RI 04h, DCD 08h). */
int usbser_notify(int kind, const u8 *p, u32 len, u32 *lines, u8 *errs)
{
    u8 st;

    if (kind == USBSER_CH340) {
        if (len < 4)
            return -1;
        st = (u8)~p[2];
        *lines = (st & 0x01 ? UART_LINE_CTS : 0) | (st & 0x02 ? UART_LINE_DSR : 0) | (st & 0x04 ? UART_LINE_RI : 0)
                 | (st & 0x08 ? UART_LINE_DCD : 0);
        return 0;
    }
    if ((kind != USBSER_PL2303 && kind != USBSER_ACM) || len < 9 || (kind == USBSER_ACM && (p[0] != 0xA1 || p[1] != 0x20)))
        return -1;
    st = p[8];
    *lines = (kind == USBSER_ACM || (st & 0x80) ? UART_LINE_CTS : 0) | (st & 0x02 ? UART_LINE_DSR : 0)
             | (st & 0x01 ? UART_LINE_DCD : 0) | (st & 0x08 ? UART_LINE_RI : 0);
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
