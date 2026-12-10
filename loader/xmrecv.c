/* XMODEM's receiving end (loader/xmrecv.h). Stop and wait: each block's bytes go to io->data before its ACK, so a
 * disk write by the BIOS between blocks loses nothing on the line. */
#include "xmrecv.h"

#define SOH 0x01
#define STX 0x02
#define EOT 0x04
#define ACK 0x06
#define NAK 0x15
#define CAN 0x18
#define ASK_TICKS 55u                           /* 3 s between asks at the start */
#define NEXT_TICKS 182u                         /* 10 s for the next block's first byte */
#define BYTE_TICKS 19u                          /* 1 s for each of a block's bytes */
#define MAX_ERRORS 10

static unsigned short crc16(const unsigned char *p, unsigned n)
{
    unsigned short c = 0;
    unsigned i;
    while (n--) {
        c ^= (unsigned short)((unsigned short)*p++ << 8);
        for (i = 0; i < 8; i++)
            c = (c & 0x8000u) ? (unsigned short)((c << 1) ^ 0x1021u) : (unsigned short)(c << 1);
    }
    return c;
}

static void purge(const struct xm_io *io)      /* (the rest of a bad block: until a second's quiet) */
{
    while (io->get(io->ctx, BYTE_TICKS) >= 0) ;
}

static long give_up(const struct xm_io *io, long why)
{
    int i;
    for (i = 0; i < 5; i++)
        io->put(io->ctx, CAN);
    return why;
}

long xm_receive(const struct xm_io *io)
{
    static unsigned char b[2 + 1024 + 2];
    unsigned long at = 0;
    unsigned char expect = 1;
    unsigned tries = 0, i, len, want;
    int crc = 1, started = 0, errors = 0, c;

    for (;;) {
        if (!started) {
            if (tries >= io->tries)
                return give_up(io, XM_NOSTART);
            crc = (tries & 3) != 3;
            io->put(io->ctx, crc ? 'C' : NAK);
            tries++;
        }
        c = io->get(io->ctx, started ? NEXT_TICKS : ASK_TICKS);
        if (c < 0) {
            if (!started)
                continue;
            if (++errors >= MAX_ERRORS)
                return give_up(io, XM_ERRORS);
            io->put(io->ctx, NAK);
            continue;
        }
        if (c == EOT && (started || at)) {
            io->put(io->ctx, ACK);
            return (long)at;
        }
        if (c == CAN) {
            if (io->get(io->ctx, BYTE_TICKS) == CAN)
                return XM_CANCEL;
            continue;
        }
        if (c != SOH && c != STX)
            continue;                           /* (noise before a block: a terminal's own bytes) */
        len = c == SOH ? 128 : 1024;
        want = 2 + len + (crc ? 2 : 1);
        for (i = 0; i < want && (c = io->get(io->ctx, BYTE_TICKS)) >= 0; i++)
            b[i] = (unsigned char)c;
        started = 1;
        if (i == want && (unsigned char)(b[0] + b[1]) == 0xFF) {
            int good;
            if (crc)
                good = crc16(b + 2, len) == (unsigned short)((unsigned)b[2 + len] << 8 | b[3 + len]);
            else {
                unsigned char s = 0;
                for (i = 0; i < len; i++)
                    s = (unsigned char)(s + b[2 + i]);
                good = s == b[2 + len];
            }
            if (good) {
                if (b[0] == (unsigned char)(expect - 1) && at) {
                    io->put(io->ctx, ACK);      /* (a block again: our ACK was lost) */
                    continue;
                }
                if (b[0] != expect)
                    return give_up(io, XM_ORDER);
                if (at + len > io->room)
                    return give_up(io, XM_TOOBIG);
                if (io->data(io->ctx, at, b + 2, len) != 0)
                    return give_up(io, XM_WRITE);
                at += len;
                expect++;
                errors = 0;
                io->put(io->ctx, ACK);
                continue;
            }
        }
        if (++errors >= MAX_ERRORS)
            return give_up(io, XM_ERRORS);
        purge(io);
        io->put(io->ctx, NAK);
    }
}

const char *xm_why(long r)
{
    switch (r) {
    case XM_NOSTART: return "nothing was sent";
    case XM_CANCEL: return "the sender cancelled";
    case XM_ERRORS: return "too many bad blocks";
    case XM_TOOBIG: return "too big for GLOSK.RCV";
    case XM_WRITE: return "a disk write failed";
    case XM_ORDER: return "blocks out of order (YMODEM? send by XMODEM)";
    }
    return "";
}
