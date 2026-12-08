/* usbser_test: kernel/drv/usbser.c (U9's adapters). FTDI's divisors decoded as the chip decodes them (an FT232B or
 * R: 3 MHz over n + k/8, AN232B-05's table of eighths, 0 and 1 for 3 and 2 MBaud): every usual speed within 3% and
 * the speed said the speed decoded; the requests that set a line going; packets in, their status bytes taken off and
 * read. "usbser_test: 0 failures" when all held. */
#include <stdio.h>
#include <string.h>

#include "../../kernel/drv/usbser.h"
#include "uart.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

/* (the chip's side: the eighths for each code, as AN232B-05 has them) */
static unsigned decode(unsigned value, unsigned index)
{
    static const unsigned eighths_of[8] = { 0, 4, 2, 1, 3, 5, 6, 7 };
    unsigned n = value & 0x3FFF, k = eighths_of[(value >> 14) | (index & 1) << 2];

    if (value == 0 && index == 0)
        return 3000000;
    if (value == 1 && index == 0)
        return 2000000;
    return (unsigned)(24000000.0 / (8 * n + k) + 0.5);
}

int main(void)
{
    static const unsigned speeds[] = { 300, 600, 1200, 2400, 4800, 9600, 14400, 19200, 38400, 57600, 115200, 230400,
                                       460800, 921600, 1000000, 1500000, 2000000, 3000000, 184, 50000, 31250 };
    struct usbser_req r[8];
    struct usbser_cfg c;
    unsigned i, n, got;
    u16 value, index;
    u8 pk[200], out[200], errs;
    u32 lines;

    for (i = 0; i < sizeof speeds / sizeof speeds[0]; i++) {
        unsigned s = ftdi_divisor(speeds[i], &value, &index), d = decode(value, index);
        double off = (double)d / speeds[i] - 1;

        CHECK(s && s == d && off < 0.03 && off > -0.03, "%u: said %u decoded %u (value %04x index %x)", speeds[i], s, d,
              value, index);
    }
    CHECK(ftdi_divisor(115200, &value, &index) && value == 26 && index == 0, "115200: %04x %x", value, index);
    CHECK(ftdi_divisor(9600, &value, &index) && value == 0x4138 && index == 0, "9600: %04x %x", value, index);
    CHECK(!ftdi_divisor(183, &value, &index) && !ftdi_divisor(3000001, &value, &index), "out of reach");
    CHECK(ftdi_divisor(1700000, &value, &index) == 1500000 && ftdi_divisor(2600000, &value, &index) == 3000000,
          "between 1.5 and 3 MBaud");

    /* the requests: open (reset, latency, speed, frame, flow, lines); then a change (speed .. lines) */
    memset(&c, 0, sizeof c);
    c.baud = 9600, c.bits = 8, c.parity = UART_PARITY_EVEN, c.stop = 2, c.flow = UART_FLOW_RTS, c.dtr = 1, c.rts = 1;
    n = usbser_reqs(USBSER_FTDI, &c, 1, r, 8, &got);
    CHECK(n == 6 && got == 9600, "open: %u requests, %u baud", n, got);
    CHECK(r[0].setup[0] == 0x40 && r[0].setup[1] == 0 && r[1].setup[1] == 9 && r[1].setup[2] == 2, "reset, latency");
    CHECK(r[2].setup[1] == 3 && r[2].setup[2] == 0x38 && r[2].setup[3] == 0x41, "speed %02x%02x", r[2].setup[3],
          r[2].setup[2]);
    CHECK(r[3].setup[1] == 4 && (r[3].setup[2] | r[3].setup[3] << 8) == (8 | 2 << 8 | 2 << 11), "frame %02x%02x",
          r[3].setup[3], r[3].setup[2]);
    CHECK(r[4].setup[1] == 2 && r[4].setup[5] == 0x01 && r[4].setup[2] == 0, "flow");
    CHECK(r[5].setup[1] == 1 && r[5].setup[2] == 3 && r[5].setup[3] == 3, "lines %02x%02x", r[5].setup[3], r[5].setup[2]);
    c.flow = UART_FLOW_XON, c.dtr = 0, c.brk = 1, c.parity = UART_PARITY_NONE, c.stop = 1;
    n = usbser_reqs(USBSER_FTDI, &c, 0, r, 8, &got);
    CHECK(n == 4 && r[0].setup[1] == 3, "change: %u", n);
    CHECK((r[1].setup[2] | r[1].setup[3] << 8) == (8 | 1 << 14), "break %02x%02x", r[1].setup[3], r[1].setup[2]);
    CHECK(r[2].setup[5] == 0x04 && r[2].setup[2] == 0x11 && r[2].setup[3] == 0x13, "xon/xoff");
    CHECK(r[3].setup[2] == 2 && r[3].setup[3] == 3, "lines: RTS alone");
    c.bits = 5;
    CHECK(!usbser_reqs(USBSER_FTDI, &c, 0, r, 8, &got), "5 bits: none");
    c.bits = 8, c.baud = 100;
    CHECK(!usbser_reqs(USBSER_FTDI, &c, 0, r, 8, &got), "100 baud: none");
    CHECK(!usbser_reqs(USBSER_CH340, &c, 0, r, 8, &got), "a kind not yet");

    /* packets in: status alone; one with data; three back to back (64, 64, then 10), the lines and errors read */
    lines = 0, errs = 0;
    pk[0] = 0x01, pk[1] = 0x60;
    CHECK(usbser_in(USBSER_FTDI, pk, 2, 64, out, &lines, &errs) == 0 && lines == 0 && errs == 0, "status alone");
    pk[0] = 0x31, pk[1] = 0x00;
    memcpy(pk + 2, "hello", 5);
    n = usbser_in(USBSER_FTDI, pk, 7, 64, out, &lines, &errs);
    CHECK(n == 5 && !memcmp(out, "hello", 5) && lines == (UART_LINE_CTS | UART_LINE_DSR), "data: %u lines %x", n, lines);
    for (i = 0; i < 138; i++)
        pk[i] = (u8)('A' + i % 26);
    pk[0] = 0xF1, pk[1] = 0x00, pk[64] = 0x01, pk[65] = 0x02, pk[128] = 0x81, pk[129] = 0x08;
    n = usbser_in(USBSER_FTDI, pk, 138, 64, out, &lines, &errs);
    CHECK(n == 62 + 62 + 8 && out[0] == pk[2] && out[61] == pk[63] && out[62] == pk[66] && out[124] == pk[130]
          && out[131] == pk[137], "three packets: %u", n);
    CHECK(lines == UART_LINE_DCD && errs == (0x02 | 0x08), "the last's lines %x, errors %x", lines, errs);
    CHECK(usbser_kind(0x0403, 0x6001) == USBSER_FTDI && usbser_kind(0x1234, 0x5678) == USBSER_NONE, "kinds");
    CHECK(usbser_kind(0x067B, 0x2303) == USBSER_PL2303 && usbser_kind(0x067B, 0x23A3) == USBSER_NONE, "PL2303 kinds");

    /* the PL2303: its start (vendor reads and writes), then the line coding (7 bytes), its flow, DTR and RTS, break */
    {
        struct usbser_req p[16];

        memset(&c, 0, sizeof c);
        c.baud = 9600, c.bits = 8, c.parity = UART_PARITY_NONE, c.stop = 1, c.dtr = 1, c.rts = 1, c.variant = 1;
        n = usbser_reqs(USBSER_PL2303, &c, 1, p, 16, &got);
        CHECK(n == 15 && got == 9600, "PL2303 open: %u requests, %u baud", n, got);
        CHECK(p[0].setup[0] == 0xC0 && p[0].setup[1] == 1 && p[0].setup[2] == 0x84 && p[0].setup[3] == 0x84
              && p[0].setup[6] == 1, "its first: a vendor read of 8484h");
        CHECK(p[1].setup[0] == 0x40 && p[1].setup[2] == 0x04 && p[1].setup[3] == 0x04 && p[1].setup[4] == 0, "0404h = 0");
        CHECK(p[10].setup[0] == 0x40 && p[10].setup[2] == 2 && p[10].setup[4] == 0x44, "register 2 = 44h (HX)");
        CHECK(p[11].setup[0] == 0x21 && p[11].setup[1] == 0x20 && p[11].setup[6] == 7
              && p[11].data[0] == 0x80 && p[11].data[1] == 0x25 && p[11].data[2] == 0 && p[11].data[4] == 0
              && p[11].data[5] == 0 && p[11].data[6] == 8, "line coding 9600 8N1");
        CHECK(p[12].setup[0] == 0x40 && p[12].setup[2] == 0 && p[12].setup[4] == 0, "no flow");
        CHECK(p[13].setup[0] == 0x21 && p[13].setup[1] == 0x22 && p[13].setup[2] == 3, "DTR and RTS");
        CHECK(p[14].setup[1] == 0x23 && p[14].setup[2] == 0 && p[14].setup[3] == 0, "no break");
        c.baud = 115200, c.bits = 7, c.parity = UART_PARITY_EVEN, c.stop = 2, c.brk = 1, c.dtr = 0, c.variant = 0;
        n = usbser_reqs(USBSER_PL2303, &c, 0, p, 16, &got);
        CHECK(n == 4 && got == 115200, "PL2303 change: %u", n);
        CHECK(p[0].data[0] == 0x00 && p[0].data[1] == 0xC2 && p[0].data[2] == 0x01 && p[0].data[4] == 2
              && p[0].data[5] == 2 && p[0].data[6] == 7, "line coding 115200 7E2");
        CHECK(p[2].setup[2] == 2 && p[3].setup[2] == 0xFF && p[3].setup[3] == 0xFF, "RTS alone, a break");
        n = usbser_reqs(USBSER_PL2303, &c, 1, p, 16, &got);
        CHECK(n == 15 && p[10].setup[4] == 0x24, "an older PL2303: register 2 = 24h");
        CHECK(!usbser_reqs(USBSER_PL2303, &c, 1, p, 15, &got), "too little room: none");
        c.baud = 50;
        CHECK(!usbser_reqs(USBSER_PL2303, &c, 0, p, 16, &got), "50 baud: none");
    }
    {                                           /* the PL2303's line state (its interrupt IN, byte 8) */
        const u8 none[10] = { 0xA1, 0x20, 0, 0, 0, 0, 2, 0, 0x00, 0 };
        const u8 all[10] = { 0xA1, 0x20, 0, 0, 0, 0, 2, 0, 0x8B, 0 };     /* CTS, RI, DSR, DCD */
        const u8 errs[10] = { 0xA1, 0x20, 0, 0, 0, 0, 2, 0, 0x74, 0 };    /* overrun, parity, framing, break */
        u32 lines = UART_LINE_CTS;
        u8 e = 0;
        CHECK(usbser_notifies(USBSER_PL2303) && !usbser_notifies(USBSER_FTDI), "who tells its state so");
        CHECK(usbser_notify(USBSER_PL2303, all, 10, &lines, &e) == 0 && e == 0
              && lines == (UART_LINE_CTS | UART_LINE_RI | UART_LINE_DSR | UART_LINE_DCD), "all four: %02x", lines);
        CHECK(usbser_notify(USBSER_PL2303, none, 10, &lines, &e) == 0 && lines == 0, "none: %02x", lines);
        CHECK(usbser_notify(USBSER_PL2303, errs, 10, &lines, &e) == 0 && e == (0x02 | 0x04 | 0x08 | 0x10) && !lines,
              "its errors as LSR's bits: %02x", e);
        CHECK(usbser_notify(USBSER_PL2303, all, 8, &lines, &e) == -1 && !lines, "too short: no state");
        CHECK(usbser_notify(USBSER_FTDI, all, 10, &lines, &e) == -1, "FTDI's are in its data");
        CHECK(usbser_notify_len(USBSER_PL2303, all, 10) == 10 && usbser_notify_len(USBSER_PL2303, all, 8) == 10,
              "the PL2303's: 10 bytes, by its header");
    }
    {                                           /* the CH340 (2026-12-08: built, not proven on a PC) */
        static const unsigned speeds[] = { 300, 1200, 2400, 9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600,
                                           2000000 };
        struct usbser_cfg c;
        struct usbser_req r[16];
        u32 n, got, i;
        u16 index;
        for (i = 0; i < sizeof speeds / sizeof *speeds; i++) {      /* (the chip's own sum: 48 MHz over its clock's
                                                                       divisions and the divisor) */
            unsigned b = speeds[i], g = ch340_divisor(b, &index), ps = index & 3, fact = (index >> 2) & 1;
            unsigned div = 256 - (index >> 8), rate = (48000000u >> (12 - 3 * ps - fact)) / div;
            CHECK(g && rate == g && (g > b ? g - b : b - g) * 100 <= b * 2 && (index & 0x80), "CH340 %u: %u (%04x)", b,
                  g, index);
        }
        CHECK(!ch340_divisor(45, &index) && !ch340_divisor(3000001, &index), "CH340 out of reach");
        memset(&c, 0, sizeof c);
        c.baud = 9600, c.bits = 8, c.stop = 1, c.dtr = 1, c.rts = 1;
        n = usbser_reqs(USBSER_CH340, &c, 1, r, 16, &got);
        CHECK(n == 5 && got >= 9580 && got <= 9620, "CH340 open: %u %u (9615: its nearest)", n, got);
        CHECK(r[0].setup[0] == 0xC0 && r[0].setup[1] == 0x5F && r[1].setup[1] == 0xA1, "version, init");
        CHECK(r[2].setup[1] == 0x9A && r[2].setup[2] == 0x12 && r[2].setup[3] == 0x13, "divisor's registers");
        CHECK(r[3].setup[2] == 0x18 && r[3].setup[3] == 0x25 && r[3].setup[4] == 0xC3 && !r[3].setup[5], "8N1: C3h");
        CHECK(r[4].setup[1] == 0xA4 && r[4].setup[2] == 0x9F, "DTR and RTS on (active low): %02x", r[4].setup[2]);
        c.bits = 7, c.parity = UART_PARITY_EVEN, c.stop = 2, c.dtr = 0, c.rts = 0;
        n = usbser_reqs(USBSER_CH340, &c, 0, r, 16, &got);
        CHECK(n == 3 && r[1].setup[4] == (0xC0 | 2 | 4 | 0x08 | 0x10) && r[2].setup[2] == 0xFF, "7E2, lines off: %02x",
              r[1].setup[4]);
        c.flow = UART_FLOW_RTS;
        CHECK(!usbser_reqs(USBSER_CH340, &c, 0, r, 16, &got), "CH340: no flow control asked of it");
    }
    {                                           /* the CP210x (AN571) */
        struct usbser_cfg c;
        struct usbser_req r[16];
        u32 n, got;
        memset(&c, 0, sizeof c);
        c.baud = 115200, c.bits = 8, c.stop = 1, c.dtr = 1, c.rts = 1, c.iface = 1;
        n = usbser_reqs(USBSER_CP210X, &c, 1, r, 16, &got);
        CHECK(n == 6 && got == 115200, "CP210x open: %u", n);
        CHECK(r[0].setup[0] == 0x41 && r[0].setup[1] == 0x00 && r[0].setup[2] == 1 && r[0].setup[4] == 1, "IFC_ENABLE");
        CHECK(r[1].setup[1] == 0x19 && r[1].setup[6] == 6 && r[1].data[4] == 0x11 && r[1].data[5] == 0x13, "SET_CHARS");
        CHECK(r[2].setup[1] == 0x1E && r[2].setup[6] == 4 && r[2].data[0] == 0x00 && r[2].data[1] == 0xC2
              && r[2].data[2] == 0x01, "SET_BAUDRATE 115200");
        CHECK(r[3].setup[1] == 0x03 && r[3].setup[2] == 0 && r[3].setup[3] == 8, "SET_LINE_CTL 8N1");
        CHECK(r[4].setup[1] == 0x13 && r[4].setup[6] == 16 && r[4].data[0] == 0x01 && r[4].data[4] == 0x40
              && r[4].data[8] == 128, "SET_FLOW: DTR and RTS held on");
        CHECK(r[5].setup[1] == 0x05 && r[5].setup[2] == 0, "SET_BREAK off");
        c.flow = UART_FLOW_RTS, c.parity = UART_PARITY_ODD, c.stop = 2, c.bits = 7;
        n = usbser_reqs(USBSER_CP210X, &c, 0, r, 16, &got);
        CHECK(n == 4 && r[1].setup[2] == (2 | 1 << 4) && r[1].setup[3] == 7, "7O2");
        CHECK(r[2].data[0] == (0x01 | 0x08) && r[2].data[4] == 0x80, "RTS/CTS: %02x %02x", r[2].data[0], r[2].data[4]);
        c.flow = UART_FLOW_XON;
        n = usbser_reqs(USBSER_CP210X, &c, 0, r, 16, &got);
        CHECK(r[2].data[4] == (0x40 | 0x03), "XON/XOFF both ways: %02x", r[2].data[4]);
        CHECK(usbser_polls(USBSER_CP210X, &c, &r[0]) && r[0].setup[0] == 0xC1 && r[0].setup[1] == 0x08
              && r[0].setup[4] == 1 && r[0].setup[6] == 1, "GET_MDMSTS");
        {
            u8 st = 0x10 | 0x80 | 0x03;
            u32 lines = 0;
            usbser_polled(USBSER_CP210X, &st, 1, &lines);
            CHECK(lines == (UART_LINE_CTS | UART_LINE_DCD), "its far lines: %02x", lines);
        }
        CHECK(!usbser_polls(USBSER_PL2303, &c, &r[0]), "only the CP210x is asked");
    }
    {                                           /* CDC-ACM (CDC 1.2, PSTN) */
        struct usbser_cfg c;
        struct usbser_req r[16];
        const u8 head[8] = { 0xA1, 0x20, 0, 0, 0, 0, 2, 0 }, state[10] = { 0xA1, 0x20, 0, 0, 0, 0, 2, 0, 0x0B, 0 };
        const u8 other[8] = { 0xA1, 0x00, 1, 0, 0, 0, 0, 0 };   /* (NETWORK_CONNECTION: not a line's state) */
        u32 n, got, lines = 0;
        u8 e = 0;
        memset(&c, 0, sizeof c);
        c.baud = 57600, c.bits = 8, c.stop = 1, c.dtr = 1, c.iface = 2;
        n = usbser_reqs(USBSER_ACM, &c, 1, r, 16, &got);
        CHECK(n == 3 && got == 57600, "ACM: %u", n);
        CHECK(r[0].setup[0] == 0x21 && r[0].setup[1] == 0x20 && r[0].setup[4] == 2 && r[0].setup[6] == 7
              && r[0].data[0] == 0x00 && r[0].data[1] == 0xE1 && r[0].data[6] == 8, "SET_LINE_CODING to interface 2");
        CHECK(r[1].setup[1] == 0x22 && r[1].setup[2] == 1 && r[2].setup[1] == 0x23, "line state, break");
        c.flow = UART_FLOW_XON;
        CHECK(!usbser_reqs(USBSER_ACM, &c, 0, r, 16, &got), "ACM: no flow control");
        CHECK(usbser_kind_class(0x02, 0x02, 0x01) == USBSER_ACM && usbser_kind_class(0x02, 0x02, 0x00) == USBSER_ACM
              && !usbser_kind_class(0x02, 0x06, 0x00), "ACM by its class");
        CHECK(!usbser_kind_class(0x02, 0x02, 0xFF), "RNDIS (02h/02h/FFh) is no serial line");
        CHECK(usbser_notify_len(USBSER_ACM, head, 8) == 10 && usbser_notify_len(USBSER_ACM, head, 4) == 8,
              "a notification's length by its header");
        CHECK(usbser_notify(USBSER_ACM, state, 10, &lines, &e) == 0
              && lines == (UART_LINE_CTS | UART_LINE_DCD | UART_LINE_DSR | UART_LINE_RI), "SERIAL_STATE: %02x", lines);
        CHECK(usbser_notify(USBSER_ACM, other, 8, &lines, &e) == -1, "not a SERIAL_STATE");
        CHECK(usbser_lines0(USBSER_ACM) == UART_LINE_CTS && !usbser_lines0(USBSER_FTDI), "ACM: CTS on to start");
    }
    {                                           /* the CH340's interrupt IN: byte 2, active low */
        const u8 p[4] = { 0, 0, (u8)~(0x01 | 0x08), 0 };
        u32 lines = 0;
        u8 e = 0;
        CHECK(usbser_notifies(USBSER_CH340) && usbser_notify(USBSER_CH340, p, 4, &lines, &e) == 0
              && lines == (UART_LINE_CTS | UART_LINE_DCD), "CH340 lines: %02x", lines);
        CHECK(usbser_notify(USBSER_CH340, p, 3, &lines, &e) == -1, "CH340: too short");
        CHECK(usbser_kind(0x1A86, 0x7523) == USBSER_CH340 && usbser_kind(0x10C4, 0xEA60) == USBSER_CP210X, "kinds");
    }
    CHECK(!strcmp(usbser_is(USBSER_FTDI), "serial-ftdi"), "is");

    printf("usbser_test: %d failures\n", fails);
    return fails != 0;
}
