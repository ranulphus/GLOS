/* OHCI host controllers (docs/v1/usb-storage.md, U3): ALi's, SiS's, NEC's, OPTi's and their add-in cards' USB 1.1,
 * driven through the calls uhci.c's devices, hubs, pads and disks use (usbhc.h's hcd_ops).
 *
 * Sources (clean room): the OpenHCI specification rev 1.0a (the registers, §7; the HCCA, the EDs and the general
 * TDs, §4; taking the controller from the BIOS's SMM by OwnershipChangeRequest, §5.1.1.3; the root hub's ports,
 * §7.4), the USB 1.1 specification (port reset, the stages of a control transfer).
 *
 * The take-over: the BIOS's ownership asked for (HcControl's IR: OCR set, then IR seen clear) or a running
 * controller stopped; then reset (HCR), its frame interval as found, the HCCA, the control and bulk lists' heads
 * and every list enabled, operational. GLOS looks at what it queued (its TDs retired: the ED's head moved on to its
 * tail, or the ED halted; then their condition codes: retired()), so the done queue is never read. Since U8 the TD a transfer or a pipe waits for has DI 0, and the
 * done queue's writing (WDH) is the interrupt that wakes the waiter (uhci.c's usb_irq); with the interrupt off
 * (no line, [usb] irq off) it is polled, as before. The ports powered (each, or all), their power's settle time
 * waited.
 *
 * The memory (one block, five pages): the HCCA at 0 (its 32 interrupt-table entries all the first interrupt ED:
 * every frame passes the pipes, as uhci.c's schedule does), the EDs at 256 (control, bulk, NPIPE pipes' in a
 * chain, the reports out's after bulk's), the TDs at 512 (control three and a dummy; two a pipe, its TD and dummy;
 * bulk's TD and dummy; the reports out's), the setup packet at 1536, a control transfer's data at 2048, the pipes'
 * 64 bytes each at 3072 and the reports out's after them; the bulk buffer (16 KB) in pages 1-4. Each ED's queue is its TDs and a dummy at its tail; the controller stops at the dummy.
 *     GLOS-USB ohci 00:02.0 mem=e0001000 ports=2 rev=10 [owner=bios]
 *
 * A bulk piece goes one TD (4 KB at most) at a time: a short packet ends a TD and the controller would go on to the
 * next one, which on an IN would then take the CSW meant for the status stage; one at a time, the piece stops there.
 * The ED's toggle carry is the endpoint's: one ED serves a stick's IN and OUT, so each transfer starts from the
 * endpoint's toggle (usb_dev's tog_bin, tog_bout) and leaves it there. */
#include <string.h>
#include "devlist.h"
#include "io.h"
#include "kprintf.h"
#include "mm.h"
#include "msc.h"
#include "timer.h"
#include "usbhc.h"

#define HcRevision          0x00
#define HcControl           0x04
#define   CTL_CBSR4         0x3u        /* control to bulk 4:1 */
#define   CTL_PLE           (1u << 2)
#define   CTL_CLE           (1u << 4)
#define   CTL_BLE           (1u << 5)
#define   CTL_HCFS          (3u << 6)
#define   HCFS_RESET        (0u << 6)
#define   HCFS_RESUME       (1u << 6)
#define   HCFS_OPER         (2u << 6)
#define   HCFS_SUSPEND      (3u << 6)
#define   CTL_IR            (1u << 8)
#define HcCommandStatus     0x08
#define   CS_HCR            (1u << 0)
#define   CS_CLF            (1u << 1)
#define   CS_BLF            (1u << 2)
#define   CS_OCR            (1u << 3)
#define HcInterruptStatus   0x0C
#define HcInterruptEnable   0x10
#define   IE_WDH            (1u << 1)       /* (U8) the done queue written: a TD we wait for is done */
#define   IE_UE             (1u << 4)       /* ... an unrecoverable error */
#define   IE_MIE            (1u << 31)      /* ... and the master enable */
#define HcInterruptDisable  0x14
#define HcHCCA              0x18
#define HcControlHeadED     0x20
#define HcControlCurrentED  0x24
#define HcBulkHeadED        0x28
#define HcBulkCurrentED     0x2C
#define HcFmInterval        0x34
#define HcFmNumber          0x3C
#define HcPeriodicStart     0x40
#define HcLSThreshold       0x44
#define HcRhDescriptorA     0x48
#define   RHA_PSM           (1u << 8)
#define   RHA_NPS           (1u << 9)
#define HcRhStatus          0x50
#define   RHS_LPSC          (1u << 16)  /* (write) global power on */
#define HcRhPortStatus(p)   (0x54 + 4 * (p))
#define   PS_CCS            (1u << 0)
#define   PS_PES            (1u << 1)
#define   PS_PRS            (1u << 4)   /* (write) its reset */
#define   PS_PPS            (1u << 8)   /* (write) its power on */
#define   PS_LSDA           (1u << 9)
#define   PS_CSC            (1u << 16)
#define   PS_PESC           (1u << 17)
#define   PS_PRSC           (1u << 20)

struct ohci {
    volatile u32 *r;
    u32 base;
    u8 *pool;
    u32 pool_phys;
    u32 *hcca;
    struct ohci_ed *ed_ctrl, *ed_bulk, *ed_int, *ed_out;
    struct ohci_td *td_ctrl, *td_int, *td_bulk, *td_out;
    u8 *setup, *data, *int_buf, *out_buf;
    u32 rev, bios;                      /* bios: the BIOS had it (IR, or running) */
};
static struct ohci ohcis[MAX_HC];

#define R(o, off) ((o)->r[(off) / 4])
#define P(o, p) ((o)->pool_phys + (u32)((const u8 *)(p) - (o)->pool))

/* (U8) A TD waited for: its delay interrupt 0, so the frame it is done in ends with the done queue written and its
   interrupt (WDH, once a frame at most); the others' 7 (ohcitd.c: none). An error's is at once whatever its DI. */
static void td_now(struct ohci_td *t) { t->info &= ~(7u << 21); }

/* A queue's TDs given to its ED (skipped meanwhile), from DATA1 if carry: the ED's queue runs to tail. */
static void queue(struct ohci_ed *ed, u32 info, u32 first, u32 tail, int carry)
{
    ed->info = info | OHCI_ED_SKIP;
    ed->tailp = tail;
    ed->headp = first | (carry ? OHCI_ED_CARRY : 0);
    ed->info = info;
}

/* The queue emptied (its head the dummy, not halted), the ED skipped. Its head is the controller's while it may
   be working on the ED: done, halted or empty, it isn't; given up on (busy), the ED is skipped and a frame or two
   waited first (OpenHCI 1.0a, 5.2.7.1). */
static void unqueue(struct ohci_ed *ed, int busy)
{
    ed->info |= OHCI_ED_SKIP;
    if (busy)
        usb_wait_ms(2);
    ed->headp = ed->tailp | (ed->headp & OHCI_ED_CARRY);
}

/* TDs t[0..n-1] done: 0 all with no error, or the first error's condition code; -1 not all done yet. */
static int done(const struct ohci_td *t, u32 n)
{
    u32 i;
    for (i = 0; i < n; i++) {
        u32 cc = OHCI_TD_CC(t[i].info);
        if (cc >= OHCI_CC_NOT_YET)
            return -1;
        if (cc != OHCI_CC_NONE)
            return (int)cc;
    }
    return 0;
}

/* TDs t[0..n-1] queued on ed: -1 while the controller has them; once retired (the ED's head moved on to its tail,
   or the ED halted on an error), as done() has them. Not by their condition codes alone: a TD of several packets
   out has NoError written in its condition code after each packet, before it is retired (QEMU's OHCI does, and
   OpenHCI's "status of the last attempted transaction" lets a chip do the same). A stick's write then took its
   data TD for done part way, wrote the status stage's TD in its place while the controller was still sending, and
   QEMU's controller died on the mixture (its buffer pointer past its end: tools/qemu/usbtest.py's copy to the
   stick, about one run in three once U8's interrupts changed when GLOS looked, 2026-12-07). */
static int retired(const struct ohci_ed *ed, const struct ohci_td *t, u32 n)
{
    u32 head = ed->headp;
    if (!(head & OHCI_ED_HALTED) && (head & ~15u) != (ed->tailp & ~15u))
        return -1;
    return done(t, n);
}

static int ohci_control(struct hc *h, u32 addr, u32 maxp, int low, const u8 setup[8], void *data, u32 *got,
                        u32 *status)
{
    struct ohci *o = h->priv;
    u32 len = setup[6] | (u32)setup[7] << 8, n, t0 = timer_ticks(), moved = 0;
    int in = setup[0] & 0x80, r;
    if (len > 1024)
        return -1;
    memcpy(o->setup, setup, 8);
    if (!in && len)
        memcpy(o->data, data, len);
    n = ohci_control_tds(o->td_ctrl, 3, P(o, o->td_ctrl), o->setup, P(o, o->setup), P(o, o->data), P(o, &o->td_ctrl[3]));
    if (!n)
        return -1;
    td_now(&o->td_ctrl[n - 1]);
    queue(o->ed_ctrl, ohci_ed_info(addr, 0, 0, low, maxp ? maxp : 8), P(o, o->td_ctrl), P(o, &o->td_ctrl[3]), 0);
    R(o, HcCommandStatus) = CS_CLF;
    for (;;) {
        u32 gen = usb_gen();
        if ((r = retired(o->ed_ctrl, o->td_ctrl, n)) >= 0)
            break;
        if (o->ed_ctrl->headp & OHCI_ED_HALTED)
            break;
        if (timer_ticks() - t0 > 512) {
            unqueue(o->ed_ctrl, 1);
            *status = 0x80000000u | o->td_ctrl[n - 1].info >> 28;   /* (a timeout: bit 31) */
            return -1;
        }
        usb_doze(h, gen);
    }
    unqueue(o->ed_ctrl, 0);
    if (r != 0) {
        *status = (u32)(r < 0 ? 0xF : r) | (o->ed_ctrl->headp & OHCI_ED_HALTED) << 8;
        return -1;
    }
    if (len)
        moved = ohci_td_moved(&o->td_ctrl[1]);
    if (in && data)
        memcpy(data, o->data, moved < len ? moved : len);
    if (got)
        *got = moved;
    return 0;
}

/* ---- interrupt pipes: an ED a pipe slot on the periodic list, its TD and dummy */

static void ohci_intr_arm(struct hc *h, struct usb_dev *d)
{
    struct ohci *o = h->priv;
    u32 k = d->pipe - 1u, maxp = d->ep_in_maxp ? d->ep_in_maxp : 8;
    struct ohci_ed *ed = &o->ed_int[k];
    struct ohci_td *t = &o->td_int[2 * k];
    int carry = (ed->headp & OHCI_ED_CARRY) != 0;
    if (maxp > 64)
        maxp = 64;
    ohci_bulk_tds(t, 1, P(o, t), 1, P(o, o->int_buf + k * 64), maxp, P(o, &t[1]));
    td_now(t);
    queue(ed, ohci_ed_info(d->addr, d->ep_in & 0xF, 2, d->low, d->ep_in_maxp ? d->ep_in_maxp : 8), P(o, t), P(o, &t[1]),
          carry);
}

static int ohci_intr_done(struct hc *h, struct usb_dev *d, const u8 **r, u32 *len, u32 *status)
{
    struct ohci *o = h->priv;
    u32 k = d->pipe - 1u;
    struct ohci_td *t = &o->td_int[2 * k];
    u32 cc = OHCI_TD_CC(t->info);
    if (cc >= OHCI_CC_NOT_YET)
        return 0;
    if (cc != OHCI_CC_NONE) {
        *status = cc;
        unqueue(&o->ed_int[k], 0);              /* (the ED halted: emptied, re-armed by the caller) */
        return -1;
    }
    *r = o->int_buf + k * 64;
    *len = ohci_td_moved(t);
    return 1;                                   /* (the toggle is the ED's carry: nothing to flip) */
}

static void ohci_intr_off(struct hc *h, struct usb_dev *d)
{
    struct ohci *o = h->priv;
    struct ohci_ed *ed = &o->ed_int[d->pipe - 1];
    unqueue(ed, (ed->headp & ~15u) != ed->tailp);       /* (a report still awaited: the controller's) */
}

/* One report out on the device's interrupt OUT endpoint (the Xbox One pad's power-on), on an ED of its own on the
   bulk list (a USB 1.1 controller doesn't care what kind of endpoint an ED's TD is for: not the disks' ED, which a
   transfer may be using), from a buffer of its own, the toggle the device's: 0, or -1. */
static int ohci_intr_out(struct hc *h, struct usb_dev *d, const u8 *data, u32 len, u32 *status)
{
    struct ohci *o = h->priv;
    struct ohci_td *t = o->td_out;
    u32 t0 = timer_ticks();
    int r;
    if (!len || len > 64)
        return -1;
    memcpy(o->out_buf, data, len);
    ohci_bulk_tds(t, 1, P(o, t), 0, P(o, o->out_buf), len, P(o, &t[1]));
    td_now(t);
    queue(o->ed_out, ohci_ed_info(d->addr, d->ep_out & 0xF, 0, d->low, d->ep_out_maxp ? d->ep_out_maxp : 8), P(o, t),
          P(o, &t[1]), d->toggle_out & 1);
    R(o, HcCommandStatus) = CS_BLF;
    for (;;) {
        u32 gen = usb_gen();
        if ((r = retired(o->ed_out, t, 1)) >= 0 || timer_ticks() - t0 >= 100)
            break;
        usb_doze(h, gen);
    }
    unqueue(o->ed_out, r < 0);
    if (r != 0) {
        *status = (u32)(r < 0 ? 0xF : r);
        return -1;
    }
    d->toggle_out ^= 1;
    return 0;
}

/* (U9) A serial adapter's packet out from its second pipe slot k: the slot's ED (on the periodic list, every frame:
   a USB 1.1 controller doesn't care that the endpoint is a bulk one) and TD, its buffer; the toggle the device's,
   carried in the ED. Not waited for: out_done looks. */
static void ohci_out_start(struct hc *h, struct usb_dev *d, u32 k, const u8 *data, u32 len)
{
    struct ohci *o = h->priv;
    struct ohci_ed *ed = &o->ed_int[k];
    struct ohci_td *t = &o->td_int[2 * k];
    memcpy(o->int_buf + k * 64, data, len);
    ohci_bulk_tds(t, 1, P(o, t), 0, P(o, o->int_buf + k * 64), len, P(o, &t[1]));
    td_now(t);
    queue(ed, ohci_ed_info(d->addr, d->ep_out & 0xF, 1, d->low, d->ep_out_maxp ? d->ep_out_maxp : 64), P(o, t),
          P(o, &t[1]), d->toggle_out & 1);
}

static int ohci_out_done(struct hc *h, struct usb_dev *d, u32 k, u32 *status)
{
    struct ohci *o = h->priv;
    int r = retired(&o->ed_int[k], &o->td_int[2 * k], 1);
    if (r < 0)
        return 0;
    unqueue(&o->ed_int[k], 0);
    if (r != 0) {
        *status = (u32)r;
        return -1;
    }
    d->toggle_out ^= 1;
    return 1;
}

/* (U9) A serial adapter's interrupt IN from its third slot k: as out_start, an IN of its packet size at most. */
static void ohci_in_start(struct hc *h, struct usb_dev *d, u32 k)
{
    struct ohci *o = h->priv;
    struct ohci_ed *ed = &o->ed_int[k];
    struct ohci_td *t = &o->td_int[2 * k];
    u32 maxp = d->ep_iin_maxp && d->ep_iin_maxp < 64 ? d->ep_iin_maxp : 64;
    ohci_bulk_tds(t, 1, P(o, t), 1, P(o, o->int_buf + k * 64), maxp, P(o, &t[1]));
    td_now(t);
    queue(ed, ohci_ed_info(d->addr, d->ep_iin & 0xF, 2, d->low, maxp), P(o, t), P(o, &t[1]), d->toggle3 & 1);
}

static int ohci_in_done(struct hc *h, struct usb_dev *d, u32 k, const u8 **r, u32 *len, u32 *status)
{
    struct ohci *o = h->priv;
    int res = retired(&o->ed_int[k], &o->td_int[2 * k], 1);
    if (res < 0)
        return 0;
    unqueue(&o->ed_int[k], 0);
    if (res != 0) {
        *status = (u32)res;
        return -1;
    }
    *r = o->int_buf + k * 64;
    *len = ohci_td_moved(&o->td_int[2 * k]);
    d->toggle3 ^= 1;
    return 1;
}

static void ohci_out_off(struct hc *h, u32 k)
{
    struct ohci *o = h->priv;
    struct ohci_ed *ed = &o->ed_int[k];
    unqueue(ed, (ed->headp & ~15u) != ed->tailp);
}

/* ---- bulk: one TD at a time (see above) */

static int ohci_bulk_ready(struct hc *h) { return h->bulk_buf ? 0 : -1; }

/* ---- (U10) a network adapter's streams: an ED each on the bulk list after the storage's and the OUT slot's, a TD a
   frame (4 KB a TD: the controller cuts it into packets; a receive's rounding lets a short packet end it), a
   zero-length TD after a frame of whole packets sent, and a dummy; the receive's STREAM_BUF buffer, the send's
   STREAM_SENDS frames (U10.5). A block of their own, made at the first. */

#define SEND_TDS (2 * STREAM_SENDS + 1)         /* (a frame and a zero-length TD each, and the dummy) */
#define S_ED(h, w) ((struct ohci_ed *)((h)->stream + 16 * (w)))
#define S_TD(h, w) ((struct ohci_td *)((h)->stream + 64 + (w) * 4 * sizeof(struct ohci_td)))   /* (the receive's 4) */
#define S_BUF(h, w) ((h)->stream + 64 + (4 + SEND_TDS) * sizeof(struct ohci_td) + (w) * STREAM_BUF)
#define S_BYTES (64 + (4 + SEND_TDS) * sizeof(struct ohci_td) + STREAM_BUF + STREAM_SENDS * STREAM_FRAME)
#define SP(h, p) ((h)->stream_phys + (u32)((const u8 *)(p) - (h)->stream))

static int stream_ready(struct hc *h)
{
    struct ohci *o = h->priv;
    int w;

    if (h->stream)
        return 0;
    if (!(h->stream = dma_alloc((S_BYTES + 4095) / 4096, &h->stream_phys)))
        return -1;
    for (w = 0; w < 2; w++) {
        S_ED(h, w)->info = OHCI_ED_SKIP;
        S_ED(h, w)->headp = S_ED(h, w)->tailp = SP(h, &S_TD(h, w)[3]);
    }
    S_ED(h, 0)->next = SP(h, S_ED(h, 1));
    S_ED(h, 1)->next = 0;
    o->ed_out->next = SP(h, S_ED(h, 0));        /* (the bulk list's last: after the storage's ED and the OUT slot's) */
    return 0;
}

static int ohci_stream_start(struct hc *h, struct usb_dev *d, int which, const u8 *data, u32 len)
{
    struct ohci *o = h->priv;
    struct ohci_td *t;
    u32 maxp = d->ep_bin_maxp, ep = (u32)d->ep_bin & 0xF;

    (void)data;
    if (which != 0 || !maxp || !len || len > STREAM_BUF || stream_ready(h) != 0)
        return -1;
    t = S_TD(h, 0);
    if (!ohci_bulk_tds(t, 1, SP(h, t), 1, SP(h, S_BUF(h, 0)), len, SP(h, &t[1])))
        return -1;
    td_now(&t[0]);
    h->stream_n[0] = 1;
    queue(S_ED(h, 0), ohci_ed_info(d->addr, ep, 0, d->low, maxp), SP(h, t), SP(h, &t[1]), d->tog_bin & 1);
    R(o, HcCommandStatus) = CS_BLF;
    return 0;
}

/* (U10.5) frames out, a TD each (and a zero-length one after a frame of whole packets) on the send's ED, the toggles
   its carry: the controller goes from one to the next by itself. */
static int ohci_stream_send(struct hc *h, struct usb_dev *d, const u8 *const *frame, const u16 *len, u32 n)
{
    struct ohci *o = h->priv;
    struct ohci_td *t;
    u32 maxp = d->ep_bout_maxp, ep = (u32)d->ep_bout & 0xF, at[STREAM_SENDS], k, tds = 0, sum = 0;

    if (!maxp || !n || stream_ready(h) != 0)
        return -1;
    for (k = 0; k < n && k < STREAM_SENDS && len[k] <= STREAM_FRAME; k++) {
        u8 *b = S_BUF(h, 1) + k * STREAM_FRAME;
        memcpy(b, frame[k], len[k]);
        at[k] = SP(h, b);
    }
    t = S_TD(h, 1);
    if (!(k = ohci_send_tds(t, SEND_TDS - 1, SP(h, t), at, len, k, maxp, 0, &tds)))
        return -1;
    t[tds - 1].next = SP(h, &t[tds]);           /* (the dummy after the last: the ED's tail) */
    td_now(&t[tds - 1]);
    for (n = 0; n < k; n++)
        sum += len[n];
    h->stream_n[1] = tds;
    h->stream_len[1] = sum;
    queue(S_ED(h, 1), ohci_ed_info(d->addr, ep, 0, d->low, maxp), SP(h, t), SP(h, &t[tds]), d->tog_bout & 1);
    R(o, HcCommandStatus) = CS_BLF;
    return (int)k;
}

static int ohci_stream_done(struct hc *h, struct usb_dev *d, int which, u8 *out, u32 room, u32 *got)
{
    struct ohci_ed *ed;
    struct ohci_td *t;
    u32 n = h->stream_n[which], moved = 0, i;
    int r;

    if (!h->stream || !n)
        return -1;
    ed = S_ED(h, which), t = S_TD(h, which);
    if ((r = retired(ed, t, n)) < 0)
        return 0;                               /* (still going: a receive waits for the device's next frame) */
    unqueue(ed, 0);
    h->stream_n[which] = 0;
    if (which == 0)
        d->tog_bin = (ed->headp & OHCI_ED_CARRY) ? 1 : 0;
    else
        d->tog_bout = (ed->headp & OHCI_ED_CARRY) ? 1 : 0;
    if (r != 0)
        return -1;
    for (i = 0; i < n; i++)
        moved += ohci_td_moved(&t[i]);
    if (which == 0 && out)
        memcpy(out, S_BUF(h, 0), moved < room ? moved : room);
    *got = moved;
    return 1;
}

static void ohci_stream_off(struct hc *h)
{
    if (!h->stream)
        return;
    unqueue(S_ED(h, 0), 1);
    unqueue(S_ED(h, 1), 1);
    h->stream_n[0] = h->stream_n[1] = 0;
}

static int ohci_bulk(struct hc *h, struct usb_dev *d, int in, u32 n, u32 *got)
{
    struct ohci *o = h->priv;
    struct ohci_td *t = o->td_bulk;
    u32 ep = (u32)(in ? d->ep_bin : d->ep_bout) & 0xF, maxp = in ? d->ep_bin_maxp : d->ep_bout_maxp, moved = 0;
    u8 *tog = in ? &d->tog_bin : &d->tog_bout;
    int r = 0;
    while (moved < n) {
        u32 now = n - moved < 4096 ? n - moved : 4096, t0 = timer_ticks(), m;
        ohci_bulk_tds(t, 1, P(o, t), in, P(o, h->bulk_buf + moved), now, P(o, &t[1]));
        td_now(t);
        queue(o->ed_bulk, ohci_ed_info(d->addr, ep, 0, d->low, maxp), P(o, t), P(o, &t[1]), *tog & 1);
        R(o, HcCommandStatus) = CS_BLF;
        for (;;) {
            u32 gen = usb_gen();
            if ((r = retired(o->ed_bulk, t, 1)) >= 0 || timer_ticks() - t0 > 5 * 1024)
                break;
            usb_doze(h, gen);
        }
        unqueue(o->ed_bulk, r < 0);
        *tog = (o->ed_bulk->headp & OHCI_ED_CARRY) ? 1 : 0;     /* (where the controller left the toggle) */
        if (r != 0) {
            *got = moved;
            return r == OHCI_CC_STALL ? MSC_STALL : -1;
        }
        m = ohci_td_moved(t);
        moved += m;
        if (m < now)
            break;                              /* (a short packet: the device has no more) */
    }
    *got = moved;
    return 0;
}

/* ---- root ports */

static int ohci_port_changed(struct hc *h, int p)
{
    struct ohci *o = h->priv;
    if (!(R(o, HcRhPortStatus(p)) & PS_CSC))
        return 0;
    R(o, HcRhPortStatus(p)) = PS_CSC;
    return 1;
}

static int ohci_port_connected(struct hc *h, int p) { return (R(((struct ohci *)h->priv), HcRhPortStatus(p)) & PS_CCS) != 0; }

static int ohci_port_reset(struct hc *h, int p, int *low)
{
    struct ohci *o = h->priv;
    u32 v, i;
    R(o, HcRhPortStatus(p)) = PS_PRS;           /* the reset: the root hub times it (10 ms), and says so (PRSC) */
    for (i = 0; i < 50; i++) {
        usb_wait_ms(2);
        if (R(o, HcRhPortStatus(p)) & PS_PRSC)
            break;
    }
    v = R(o, HcRhPortStatus(p));
    R(o, HcRhPortStatus(p)) = PS_PRSC | PS_PESC;
    if (!(v & PS_CCS))
        return -1;
    if (!(v & PS_PES)) {
        kprintf("GLOS-USB port=%d error=enable status=%08x\n", p + 1, v);
        return -1;
    }
    *low = (v & PS_LSDA) != 0;
    return 0;
}

/* ---- the controller */

static void ohci_leave(struct hc *h)
{
    struct ohci *o = h->priv;
    R(o, HcInterruptDisable) = 0xC000007Fu;
    R(o, HcControl) &= ~(CTL_PLE | CTL_CLE | CTL_BLE);
    usb_wait_ms(2);
    R(o, HcCommandStatus) = CS_HCR;             /* (reset, as GLOS took it; a BIOS's SMM that had it is not given it
                                                   back: its USB keyboard after GLOS waits for the next start) */
}

static u32 ohci_stat(struct hc *h, char *b, u32 room)
{
    struct ohci *o = h->priv;
    return (u32)ksnprintf(b, room, "ohci %02x:%02x.%u mem=%x ports=%u frame=%u\n", h->pci->bus, h->pci->dev, h->pci->fn,
                          o->base, h->ports, R(o, HcFmNumber) & 0xFFFF);
}

static u32 ohci_detail(struct hc *h, char *b, u32 room)
{
    struct ohci *o = h->priv;
    return (u32)ksnprintf(b, room, "%u ports, its registers at %x\n", h->ports, o->base);
}

/* (U8) HcInterruptStatus's causes that are enabled, cleared by 1s (WDH's clearing lets the controller write the
   done queue again: GLOS reads its TDs' condition codes, not that queue). */
static u32 ohci_intr(struct hc *h, int ack)
{
    struct ohci *o = h->priv;
    u32 st = R(o, HcInterruptStatus) & R(o, HcInterruptEnable) & 0x7Fu;
    if (st & IE_UE)
        h->died = 1;                            /* (it stops: irq_check says so) */
    if (st && ack)
        R(o, HcInterruptStatus) = st;
    return st;
}

static void ohci_intr_on(struct hc *h, int on)
{
    struct ohci *o = h->priv;
    if (on)
        R(o, HcInterruptEnable) = IE_MIE | IE_WDH | IE_UE;
    else
        R(o, HcInterruptDisable) = 0xC000007Fu;
}

/* (2026-12-31, usbidle.h) Suspended (USBSUSPEND), the controller stops its lists and its frames, and with them its
   write of the frame number to the HCCA every millisecond; its root hub's registers keep the ports' status. Out of
   it as Linux's ohci_rh_resume has it: USBRESUME 20 ms (USB 1.1 7.1.7.7) and a little, then USBOPERATIONAL, the
   lists where they were (nothing on them: idle_look stops none with a device). */
static void ohci_run(struct hc *h, int on)
{
    struct ohci *o = h->priv;
    u32 ctl = R(o, HcControl);
    if (!on) {
        R(o, HcControl) = (ctl & ~CTL_HCFS) | HCFS_SUSPEND;
        (void)R(o, HcControl);                  /* (the write posted) */
        usb_wait_ms(7);
        return;
    }
    if ((ctl & CTL_HCFS) == HCFS_OPER)
        return;
    R(o, HcControl) = (ctl & ~CTL_HCFS) | HCFS_RESUME;
    usb_wait_ms(33);                            /* (20, and the 32 ms frame counter's 12 and 1: Linux's) */
    R(o, HcControl) = (R(o, HcControl) & ~CTL_HCFS) | HCFS_OPER;
    (void)R(o, HcControl);
    usb_wait_ms(3);
}

static const struct hcd_ops ohci_ops = {
    "ohci", ohci_control, ohci_intr_arm, ohci_intr_done, ohci_intr_off, ohci_intr_out, ohci_bulk_ready, ohci_bulk,
    ohci_port_changed, ohci_port_connected, ohci_port_reset, ohci_leave, ohci_stat, ohci_detail, 0, 0, 0,
    ohci_intr, ohci_intr_on, ohci_out_start, ohci_out_done, ohci_out_off, ohci_in_start, ohci_in_done,
    ohci_stream_start, ohci_stream_done, ohci_stream_off, ohci_stream_send, ohci_run,
};

int ohci_take(struct hc *h, struct pci_dev *pd)
{
    struct ohci *o;
    u32 ctl, fi, cmd, i, a, ports, pwr;
    for (i = 0; i < MAX_HC && ohcis[i].r; i++) ;
    if (i == MAX_HC)
        return -2;
    o = &ohcis[i];
    memset(h, 0, sizeof *h);
    memset(o, 0, sizeof *o);
    if ((pd->bar[0] & 1) || !(pd->bar[0] & ~0xFFFu))
        return -1;
    o->base = pd->bar[0] & ~0xFFFu;
    if (!(o->r = mm_dev_map(o->base, 4096)))
        return -1;
    if (!(o->pool = dma_alloc(5, &o->pool_phys))) {
        o->r = 0;
        return -2;
    }
    h->ops = &ohci_ops, h->priv = o, h->pci = pd;
    o->hcca = (u32 *)o->pool;
    o->ed_ctrl = (struct ohci_ed *)(o->pool + 256);
    o->ed_bulk = o->ed_ctrl + 1;
    o->ed_int = o->ed_ctrl + 2;
    o->ed_out = o->ed_int + NPIPE;
    o->td_ctrl = (struct ohci_td *)(o->pool + 512);
    o->td_int = o->td_ctrl + 4;
    o->td_bulk = o->td_int + 2 * NPIPE;
    o->td_out = o->td_bulk + 2;
    o->setup = o->pool + 1536;
    o->data = o->pool + 2048;
    o->int_buf = o->pool + 3072;
    o->out_buf = o->int_buf + NPIPE * 64;
    h->bulk_buf = o->pool + 4096;
    o->ed_ctrl->info = OHCI_ED_SKIP;
    o->ed_ctrl->headp = o->ed_ctrl->tailp = P(o, &o->td_ctrl[3]);
    o->ed_bulk->info = OHCI_ED_SKIP;
    o->ed_bulk->headp = o->ed_bulk->tailp = P(o, &o->td_bulk[1]);
    o->ed_bulk->next = P(o, o->ed_out);
    o->ed_out->info = OHCI_ED_SKIP;
    o->ed_out->headp = o->ed_out->tailp = P(o, &o->td_out[1]);
    for (i = 0; i < NPIPE; i++) {               /* the pipes' EDs in a chain, every frame's */
        o->ed_int[i].info = OHCI_ED_SKIP;
        o->ed_int[i].headp = o->ed_int[i].tailp = P(o, &o->td_int[2 * i + 1]);
        o->ed_int[i].next = i + 1 < NPIPE ? P(o, &o->ed_int[i + 1]) : 0;
    }
    for (i = 0; i < 32; i++)
        o->hcca[i] = P(o, &o->ed_int[0]);
    cmd = pci_read32(pd->bus, pd->dev, pd->fn, 0x04);
    pci_write32(pd->bus, pd->dev, pd->fn, 0x04, (cmd & 0xFFFF) | 0x0006);       /* memory space, bus master */
    o->rev = R(o, HcRevision) & 0xFF;
    ctl = R(o, HcControl);
    R(o, HcInterruptDisable) = 0xC000007Fu;
    if (ctl & CTL_IR) {                         /* the BIOS's SMM has it: asked to let go, a second at most */
        o->bios = 1;
        R(o, HcCommandStatus) = CS_OCR;
        for (i = 0; i < 100 && (R(o, HcControl) & CTL_IR); i++)
            usb_wait_ms(10);
        if (R(o, HcControl) & CTL_IR)
            kprintf("GLOS-USB ohci %02x:%02x.%u owner=bios-kept: taken all the same\n", pd->bus, pd->dev, pd->fn);
    } else if ((ctl & CTL_HCFS) != HCFS_RESET) {        /* a BIOS's driver without SMM: stopped */
        o->bios = 1;
        if ((ctl & CTL_HCFS) != HCFS_OPER) {
            R(o, HcControl) = (ctl & ~CTL_HCFS) | HCFS_RESUME;
            usb_wait_ms(20);
        }
    }
    fi = R(o, HcFmInterval) & 0x3FFF;
    if (fi < 11000 || fi > 13000)
        fi = 11999;
    R(o, HcCommandStatus) = CS_HCR;             /* (done in 10 us: watched, not slept on) */
    for (i = 0; i < 100000 && (R(o, HcCommandStatus) & CS_HCR); i++) ;
    /* (After a reset the controller is suspended, and wants to be operational within 2 ms: everything at once.) */
    R(o, HcFmInterval) = ((R(o, HcFmInterval) & (1u << 31)) ^ (1u << 31)) | (((fi - 210) * 6 / 7) << 16) | fi;
    R(o, HcPeriodicStart) = fi * 9 / 10;
    R(o, HcLSThreshold) = 0x628;
    R(o, HcHCCA) = o->pool_phys;
    R(o, HcControlHeadED) = P(o, o->ed_ctrl);
    R(o, HcControlCurrentED) = 0;
    R(o, HcBulkHeadED) = P(o, o->ed_bulk);
    R(o, HcBulkCurrentED) = 0;
    R(o, HcInterruptStatus) = 0xC000007Fu;
    R(o, HcControl) = HCFS_OPER | CTL_PLE | CTL_CLE | CTL_BLE | CTL_CBSR4;
    a = R(o, HcRhDescriptorA);
    ports = a & 0xFF;
    if (ports > MAX_PORTS)
        ports = MAX_PORTS;
    h->ports = (u8)ports;
    if (!(a & RHA_NPS)) {                       /* power switched: all of them (the ganged ports), and each */
        R(o, HcRhStatus) = RHS_LPSC;
        if (a & RHA_PSM)
            for (i = 0; i < ports; i++)
                R(o, HcRhPortStatus(i)) = PS_PPS;
    }
    pwr = (a >> 24) * 2;                        /* its power-on-to-power-good, in 2 ms units */
    usb_wait_ms(pwr < 20 ? 20 : pwr);
    pd->keeper = DEV_GLOS;
    pci_claim(pd);
    kprintf("GLOS-USB ohci %02x:%02x.%u mem=%x ports=%u rev=%x%s\n", pd->bus, pd->dev, pd->fn, o->base, ports, o->rev,
            o->bios ? " owner=bios" : "");
    return 0;
}
