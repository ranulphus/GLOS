/* loader/xmrecv.c against a simulated sender: CRC and checksum senders, 128 and 1,024-byte blocks, a damaged block, a
 * lost ACK (the block again), noise before the first block, a block cut short, too big, cancelled, YMODEM's block 0,
 * nothing sent. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../loader/xmrecv.h"

static unsigned char src[20000], dst[20000];
static unsigned long src_n;
static unsigned char q[4096];
static unsigned qh, qt;
static int crc_mode, started, blk, block_len, csum_only, damage_blk, lose_ack_blk, cut_blk, cancel_blk, ymodem;
static int noise, sent_eot, asks, nak_asks, deaf;
static unsigned long wrote;

static unsigned short crc16(const unsigned char *p, unsigned n)
{
    unsigned short c = 0;
    unsigned i;
    while (n--) {
        c ^= (unsigned short)(*p++ << 8);
        for (i = 0; i < 8; i++)
            c = (c & 0x8000) ? (unsigned short)((c << 1) ^ 0x1021) : (unsigned short)(c << 1);
    }
    return c;
}

static void qput(unsigned char c) { q[qt++ % sizeof q] = c; }

static void send_block(int n, int first)        /* block n (1-based), its bytes queued */
{
    unsigned char d[1024];
    unsigned i, len = (unsigned)block_len;
    unsigned long off = (unsigned long)(n - 1) * len;
    int cut = first && n == cut_blk;
    if (ymodem && n == 1 && first) {            /* (YMODEM's block 0, a file name) */
        memset(d, 0, 128);
        strcpy((char *)d, "GLOSK.BIN");
        qput(0x01), qput(0), qput(0xFF);
        for (i = 0; i < 128; i++) qput(d[i]);
        i = crc16(d, 128);
        qput((unsigned char)(i >> 8)), qput((unsigned char)i);
        return;
    }
    for (i = 0; i < len; i++)
        d[i] = off + i < src_n ? src[off + i] : 0x1A;
    qput(len == 128 ? 0x01 : 0x02);
    qput((unsigned char)n), qput((unsigned char)~n);
    for (i = 0; i < len; i++)
        qput((unsigned char)(first && n == damage_blk && i == 7 ? d[i] ^ 0x40 : d[i]));
    if (cut) {                                  /* (a block cut short: half its bytes) */
        qt -= len / 2;
        return;
    }
    if (crc_mode) {
        unsigned c = crc16(d, len);
        qput((unsigned char)(c >> 8)), qput((unsigned char)c);
    } else {
        unsigned char s = 0;
        for (i = 0; i < len; i++) s = (unsigned char)(s + d[i]);
        qput(s);
    }
}

static int blocks(void) { return (int)((src_n + (unsigned long)block_len - 1) / (unsigned long)block_len); }

static int get(void *ctx, unsigned ticks)
{
    (void)ctx, (void)ticks;
    return qh == qt ? -1 : q[qh++ % sizeof q];
}

static int resent[64];

static void put(void *ctx, unsigned char c)
{
    (void)ctx;
    if (deaf)
        return;
    if (!started) {
        if (c == 'C') asks++;
        if (c == 0x15) nak_asks++;
        if ((c == 'C' && !csum_only) || c == 0x15) {
            crc_mode = c == 'C';
            started = 1, blk = 1;
            if (noise) qput('x'), qput('\r');
            send_block(1, 1);
        }
        return;
    }
    if (c == 0x06) {                            /* ACK */
        if (blk == lose_ack_blk && !resent[blk]) {      /* (the ACK lost: the block again) */
            resent[blk] = 1;
            send_block(blk, 0);
            return;
        }
        if (sent_eot)
            return;
        if (++blk > blocks()) {
            qput(0x04), sent_eot = 1;
            return;
        }
        if (blk == cancel_blk) {
            qput(0x18), qput(0x18);
            return;
        }
        send_block(blk, 1);
    } else if (c == 0x15) {                     /* NAK: again */
        if (sent_eot)
            qput(0x04);
        else
            send_block(blk, 0);
    }
}

static int data(void *ctx, unsigned long at, const unsigned char *d, unsigned n)
{
    (void)ctx;
    if (at != wrote)
        return -1;
    memcpy(dst + at, d, n);
    wrote += n;
    return 0;
}

static int fails;

static long run(const char *name, unsigned long n, int len, unsigned long room, long want)
{
    struct xm_io io = { get, put, data, 0, 0, 20 };
    long r;
    unsigned long i;
    io.room = room;
    qh = qt = 0, started = 0, sent_eot = 0, wrote = 0, asks = nak_asks = 0;
    memset(resent, 0, sizeof resent);
    src_n = n, block_len = len;
    for (i = 0; i < n; i++)
        src[i] = (unsigned char)(i * 7 + (i >> 8));
    memset(dst, 0, sizeof dst);
    r = xm_receive(&io);
    if (r != want || (want >= 0 && memcmp(src, dst, n) != 0)) {
        printf("FAIL %s: got %ld want %ld (%s)\n", name, r, want, r < 0 ? xm_why(r) : "data");
        fails++;
    } else
        printf("ok   %s: %ld%s%s\n", name, r, r < 0 ? " " : "", r < 0 ? xm_why(r) : "");
    damage_blk = lose_ack_blk = cut_blk = cancel_blk = ymodem = csum_only = noise = 0;
    return r;
}

int main(void)
{
    run("crc 1k", 5000, 1024, 20000, 5120);
    run("crc 128", 1000, 128, 20000, 1024);
    run("exact blocks", 4096, 1024, 4096, 4096);
    csum_only = 1;
    run("checksum sender", 3000, 128, 20000, 3072);
    if (nak_asks != 1 || asks != 3)
        printf("FAIL checksum asks: C %d NAK %d\n", asks, nak_asks), fails++;
    damage_blk = 3;
    run("damaged block 3", 5000, 1024, 20000, 5120);
    lose_ack_blk = 2;
    run("lost ACK block 2", 5000, 1024, 20000, 5120);
    noise = 1;
    run("noise first", 2000, 1024, 20000, 2048);
    cut_blk = 2;
    run("block 2 cut short", 5000, 1024, 20000, 5120);
    run("too big", 5000, 1024, 4096, -4);
    cancel_blk = 3;
    run("cancelled", 5000, 1024, 20000, -2);
    ymodem = 1;
    run("ymodem", 5000, 1024, 20000, -6);
    {   /* (nothing sent: no sender, 20 asks) */
        struct xm_io io = { get, put, data, 0, 20000, 20 };
        qh = qt = 0, deaf = 1;
        if (xm_receive(&io) != -1)
            printf("FAIL nothing sent\n"), fails++;
        else
            printf("ok   nothing sent\n");
        deaf = 0;
    }
    printf("%s\n", fails ? "xmrecv_test: FAIL" : "xmrecv_test: ok");
    return fails != 0;
}
