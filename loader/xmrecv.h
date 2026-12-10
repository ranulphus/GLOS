/* XMODEM's receiving end for GLOSLDR.SYS: the native rescue's kernel sent over the PC's own serial port when no kernel
 * on the disk starts (docs/v1/native-dos.md, hosted mode's end, step 2). Plain C over callbacks, as 16-bit Open Watcom
 * and the host's compiler both take it (tests/host/xmrecv_test.c). Blocks of 128 bytes (SOH) and 1,024 (STX,
 * XMODEM-1K), CRC-16 or the old checksum: the receiver asks with 'C' for CRC, every fourth time with NAK for a
 * checksum sender. Not YMODEM: its block 0 cancels. */
#ifndef XMRECV_H
#define XMRECV_H

struct xm_io {
    int (*get)(void *ctx, unsigned ticks);      /* the next byte, or -1 after ticks (18.2 a second) without one */
    void (*put)(void *ctx, unsigned char c);
    int (*data)(void *ctx, unsigned long at, const unsigned char *d, unsigned n);   /* a block's bytes: 0, or -1 */
    void *ctx;
    unsigned long room;                         /* the bytes data may take */
    unsigned tries;                             /* asks before giving up, 3 s each */
};

enum { XM_NOSTART = -1, XM_CANCEL = -2, XM_ERRORS = -3, XM_TOOBIG = -4, XM_WRITE = -5, XM_ORDER = -6 };

/* The bytes received (whole blocks, the last one's padding too), or XM_*. */
long xm_receive(const struct xm_io *io);
const char *xm_why(long r);                     /* a negative result in words */

#endif
