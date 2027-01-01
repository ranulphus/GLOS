/* UHCI host controllers (docs/gamepad.md J2, PRD D74): GLOS takes each one from the BIOS and DOS, and finds what is
 * on its root ports.
 *
 * Sources (clean room): Intel's Universal Host Controller Interface Design Guide rev 1.1 (the registers, the frame
 * list, TDs and QHs); the PIIX4 datasheet (the legacy support register at configuration C0h); the USB 1.1
 * specification (port reset, enumeration's requests, the descriptors).
 *
 * The take-over: the legacy support register cleared (no SMI, no PCI interrupt line, its status bits cleared), the
 * controller stopped, globally reset (the bus too) and reset, then run with GLOS's frame list. Its interrupt (U8,
 * 2026-12-07: IOC, short packet, errors; the legacy register's routing to the line) is turned on once every
 * controller is taken (irq_start), its handler chained on the line beside the other drivers' there (bench-g400:
 * IRQ 11, the e100's); polled as before with no usable line or [usb] irq = off (see "interrupts" below). Its PCI
 * function and ports then read as absent to DOS (pci_claim, vdev_hide). A controller the
 * BIOS was using for its USB keyboard emulation (the register's SMI enable) is taken too: GLOS's own keyboard and
 * mouse drivers stand in. At glos exit (usb_leave) each is stopped and reset, and the register put back as found
 * (whether a BIOS's emulation then picks up again is to be seen on a PC that has it on).
 *
 * The schedule: each frame of the 1024 points into a skeleton of queue heads, one for each period of 1 to 32 frames,
 * the interrupt pipes' QHs behind their periods' (J4; their intervals since 2026-12-07: pipe_link) and the control
 * QH last. A control transfer's TDs hang from the control QH; its last TD asks for an interrupt (IOC),
 * and the transfer's thread waits for it (a few ticks at most; a tick at a time when polled).
 *
 * Root ports: the thread looks every 100 ms (UHCI has no interrupt for a port's change).
 *     GLOS-USB irq=11 hc=uhci                              (its interrupt on: its line)
 *     GLOS-USB irq=polled hc=uhci line=0 why=no-line       (... or not: config, no-line, kernel-line, none)
 *     GLOS-USB irq=off hc=ohci line=11 why=not-heard irqs=N (its interrupt never came: polled from then on) A device that connects: the port reset (50 ms) and enabled, its speed
 * read; then at address 0 the first 8 bytes of its device descriptor (the control endpoint's packet size), its
 * address, its whole device descriptor, its configuration with interfaces and endpoints, and SET_CONFIGURATION.
 *     GLOS-USB uhci 00:02.2 io=ff00 ports=2 legsup=0000 [reset=slow]
 *     GLOS-USB port=1 speed=low id=081f:e401 class=00/00/00 if=03/00/00 in=81/8/10 out=- is=hid
 *     GLOS-USB port=1 gone
 *     GLOS-USB port=2 error=STEP status=XXXXXXXX           (a transfer that failed: the step, the TD's status) */
#include <string.h>
#include "dev.h"
#include "devlist.h"
#include "glos/bootinfo.h"
#include "hid.h"
#include "io.h"
#include "joy.h"
#include "kcfg.h"
#include "kprintf.h"
#include "mm.h"
#include "msc.h"
#include "pci.h"
#include "sched.h"
#include "timer.h"
#include "usb.h"
#include "glos/api.h"
#include "usbhc.h"
#include "usbkbd.h"
#include "line.h"
#include "usbline.h"
#include "usbnet.h"
#include "usbser.h"
#include "usbidle.h"
#include "vdos.h"
#include "vm.h"
#include "xpad.h"

#define USBCMD          0x00
#define USBSTS          0x02
#define USBINTR         0x04
#define FRNUM           0x06
#define FRBASE          0x08
#define SOFMOD          0x0C
#define PORTSC(p)       (0x10 + 2 * (p))

#define CMD_RS          0x0001
#define CMD_HCRESET     0x0002
#define CMD_GRESET      0x0004
#define CMD_CF          0x0040
#define CMD_MAXP        0x0080
#define STS_HCH         0x0020

#define PS_CCS          0x0001          /* a device is there */
#define PS_CSC          0x0002          /* ... which changed (write 1 to clear) */
#define PS_PE           0x0004          /* the port is enabled */
#define PS_PEC          0x0008          /* ... which changed (write 1 to clear) */
#define PS_LSDA         0x0100          /* a low-speed device */
#define PS_PR           0x0200          /* reset */
#define PS_RW           0x1244          /* the bits a write keeps (PE, RD, PR, SUSP); CSC and PEC are cleared by 1s */

#define UHCI_LEGSUP     0xC0
#define LEGSUP_SMIEN    0x0010
#define LEGSUP_CLEAR    0x8F00          /* its status bits: a 1 clears them */
#define LEGSUP_PIRQ     0x2000          /* (U8) its interrupt to its PCI line (USBPIRQDEN) */
#define INTR_ON         0x000D          /* (U8) timeout/CRC, IOC, short packet */
#define STS_INTR        0x001B          /* (U8) USBINT, error, host system error, process error (a 1 clears them) */


static struct hc hc[MAX_HC];
static int nhc;
static struct usb_dev dev[MAX_DEV];
static struct hid_pad pads[MAX_DEV];    /* a pad's report layout, by its device's index */
static u8 pad_used[JOY_PADS];
static u8 last_report[MAX_DEV][64];     /* a pipe's last report, so that only a change goes on (some pads, the */
static u8 last_len[MAX_DEV];            /* owner's 081f:e401 among them, answer every poll despite SET_IDLE(0)) */
static u8 next_addr = 1;
static u32 rep_code, rep_next, rep_delay = 512, rep_every = 102;      /* a USB keyboard's repeat (GLOS's: in ticks) */
static volatile u8 leds_want, leds_due;  /* the LEDs (HID's bits: 1 Num, 2 Caps, 4 Scroll), to be sent */

static void usb_poke(void);
static void detach(struct hc *h, int p);
static const struct hcd_ops uhci_ops;
static void doze(struct hc *h, u32 gen, int plain);

/* A program set the keyboard's LEDs (the byte after EDh: 1 Scroll, 2 Num, 4 Caps Lock): USB keyboards' follow. */
void usb_kbd_leds(u8 ps2)
{
    leds_want = (u8)((ps2 >> 1 & 1) | (ps2 >> 2 & 1) << 1 | (ps2 & 1) << 2);
    leds_due = 1;
    usb_poke();                                 /* (U8: the thread may be waiting for an interrupt) */
}

static int control(struct hc *h, u32 addr, u32 maxp, int low, const u8 setup[8], void *data, u32 *got, u32 *status);

/* SET_REPORT: a keyboard's LED output report (HID 1.11 §7.2.2; the boot keyboard's report, appendix B.1). */
static void kbd_leds(struct hc *h, struct usb_dev *d, u8 leds)
{
    u8 s[8] = { 0x21, 0x09, 0x00, 0x02, d->ifnum, 0, 1, 0 };
    u32 status;
    control(h, d->addr, d->maxp0, d->low, s, &leds, 0, &status);
}
static int started;
static int left;                        /* left to the BIOS (usb_late) */

#define PHYS(h, p) ((h)->pool_phys + (u32)((const u8 *)(p) - (h)->pool))

/* ---- registers, waits */

static int leaving;                     /* glos exit: the kernel's tick has stopped, so nothing may sleep */

static void wait_ms(u32 ms)
{
    if (leaving) {                              /* (a port read takes about a microsecond, as e100.c's pause) */
        u32 n = ms * 1000;
        while (n--)
            inb(0x80);
        return;
    }
    thread_sleep_until(timer_ticks() + (ms * 1024 + 999) / 1000 + 1);
}

void usb_wait_ms(u32 ms) { wait_ms(ms); }

static void port_write(struct hc *h, int p, u16 v) { outw((u16)(h->io + PORTSC(p)), v); }

static void spin_us(u32 us)                     /* (a port read takes about a microsecond) */
{
    while (us--)
        inb(0x80);
}

static int fail_td = -1;                        /* uhci_control's failed TD: 0 the setup, the last the status */
static u16 port_read(struct hc *h, int p) { return inw((u16)(h->io + PORTSC(p))); }

static int stop(struct hc *h)
{
    int i;
    outw((u16)(h->io + USBCMD), 0);
    for (i = 0; i < 20 && !(inw((u16)(h->io + USBSTS)) & STS_HCH); i++)
        wait_ms(1);
    return (inw((u16)(h->io + USBSTS)) & STS_HCH) != 0;
}

/* HCRESET clears itself when done (86Box's model never clears it: slow_reset, and on after 10 ms). */
static void reset(struct hc *h)
{
    int i;
    outw((u16)(h->io + USBCMD), CMD_HCRESET);
    for (i = 0; i < 10 && (inw((u16)(h->io + USBCMD)) & CMD_HCRESET); i++)
        wait_ms(1);
    if (inw((u16)(h->io + USBCMD)) & CMD_HCRESET)
        h->slow_reset = 1;
    outw((u16)(h->io + USBCMD), 0);
}

/* ---- control transfers */

/* One control transfer to a device: 0, or -1 (the step's TD status logged by the caller in *status). data: in, the
   buffer filled (up to setup's length; *got the bytes that came); out, its bytes sent. */
static void take_lock(volatile u8 *busy, struct waitq *q)
{
    for (;;) {
        u32 f = irq_save();
        if (!*busy) {
            *busy = 1;
            irq_restore(f);
            return;
        }
        irq_restore(f);
        thread_wait(waitq_named(q, "usb"), timer_ticks() + 2);
    }
}

static void give_lock(volatile u8 *busy, struct waitq *q)
{
    u32 f = irq_save();
    *busy = 0;
    thread_wake(q);
    irq_restore(f);
}

static int control(struct hc *h, u32 addr, u32 maxp, int low, const u8 setup[8], void *data, u32 *got, u32 *status)
{
    int r;
    if (leaving)
        return h->ops->control(h, addr, maxp, low, setup, data, got, status);
    take_lock(&h->ctrl_busy, &h->ctrl_q);
    r = h->ops->control(h, addr, maxp, low, setup, data, got, status);
    give_lock(&h->ctrl_busy, &h->ctrl_q);
    return r;
}

static int uhci_control(struct hc *h, u32 addr, u32 maxp, int low, const u8 setup[8], void *data, u32 *got,
                        u32 *status)
{
    u32 len = setup[6] | (u32)setup[7] << 8, n, i, t0 = timer_ticks(), moved = 0;
    int in = setup[0] & 0x80;
    if (len > 1024)
        return -1;
    memcpy(h->setup, setup, 8);
    if (!in && len)
        memcpy(h->data, data, len);
    n = uhci_control_tds(h->td, NTD, PHYS(h, h->td), h->setup, PHYS(h, h->setup), PHYS(h, h->data), addr, maxp,
                         low);
    if (!n)
        return -1;
    h->qh_ctrl->elem = PHYS(h, h->td);          /* (the controller takes it from the next frame on) */
    for (;;) {
        u32 gen = usb_gen(), last = h->td[n - 1].ctrl;
        if (!(last & UHCI_TD_ACTIVE))
            break;
        for (i = 0; i + 1 < n; i++) {           /* the TDs done so far: an error ends it; a short IN packet */
            u32 c = h->td[i].ctrl;              /* (SPD) leaves the queue stopped at that TD: on to the status */
            if (c & UHCI_TD_ACTIVE)             /* stage */
                break;
            if (c & UHCI_TD_ERRORS) {
                h->qh_ctrl->elem = UHCI_LP_T;
                *status = c;
                fail_td = (int)i;
                return -1;
            }
            if (in && i > 0 && UHCI_TD_ACTLEN(c) < (((h->td[i].token >> 21) + 1) & 0x7FFu)) {
                h->qh_ctrl->elem = PHYS(h, &h->td[n - 1]);
                break;
            }
        }
        if (timer_ticks() - t0 > 512) {
            h->qh_ctrl->elem = UHCI_LP_T;
            *status = last | 0x80000000u;       /* (a timeout: bit 31) */
            return -1;
        }
        doze(h, gen, 1);
    }
    h->qh_ctrl->elem = UHCI_LP_T;
    if (h->td[n - 1].ctrl & UHCI_TD_ERRORS) {
        *status = h->td[n - 1].ctrl;
        fail_td = (int)(n - 1);
        return -1;
    }
    for (i = 1; i + 1 < n; i++)
        if (!(h->td[i].ctrl & UHCI_TD_ACTIVE))
            moved += UHCI_TD_ACTLEN(h->td[i].ctrl);
    if (in && data)
        memcpy(data, h->data, moved < len ? moved : len);
    if (got)
        *got = moved;
    return 0;
}

static int get_desc(struct hc *h, u32 addr, u32 maxp, int low, u8 type, u8 index, u16 len, u8 *out, u32 *got,
                    u32 *status)
{
    u8 s[8] = { 0x80, 6, index, type, 0, 0, (u8)len, (u8)(len >> 8) };
    return control(h, addr, maxp, low, s, out, got, status);
}

/* (2.37) A string descriptor (index: the device descriptor's iManufacturer or iProduct), US English, as UTF-8 into
   out (room bytes, NUL ended): "" for none, or where the device refuses or doesn't answer (cheap ones stall it; no
   retry, nothing reset: a name is never worth a device). */
static void get_string(struct hc *h, const struct usb_dev *d, u8 index, char *out, u32 room)
{
    u8 s[8] = { 0x80, 6, index, 3, 0x09, 0x04, 64, 0 }, b[64];
    u32 got = 0, status, i, o = 0;

    out[0] = 0;
    if (!index || control(h, d->addr, d->maxp0, d->low, s, b, &got, &status) != 0 || got < 4 || b[1] != 3)
        return;
    if (b[0] < got)
        got = b[0];
    for (i = 2; i + 1 < got; i += 2) {
        u32 c = b[i] | (u32)b[i + 1] << 8, k = c < 0x80 ? 1 : c < 0x800 ? 2 : 3;
        if (o + k + 1 > room)
            break;
        if (c < 0x20)
            out[o++] = '?';
        else if (k == 1)
            out[o++] = (char)c;
        else if (k == 2) {
            out[o++] = (char)(0xC0 | c >> 6);
            out[o++] = (char)(0x80 | (c & 0x3F));
        } else {
            out[o++] = (char)(0xE0 | c >> 12);
            out[o++] = (char)(0x80 | ((c >> 6) & 0x3F));
            out[o++] = (char)(0x80 | (c & 0x3F));
        }
    }
    while (o && out[o - 1] == ' ')              /* (makers pad their strings with spaces) */
        o--;
    out[o] = 0;
}

/* ---- devices */

static const char *what(const struct usb_dev *d)
{
    u8 c = d->dclass ? d->dclass : d->iclass, s = d->dclass ? d->dsub : d->isub, p = d->dclass ? d->dproto : d->iproto;
    if (c == 0x09)
        return "hub";
    if (c == 0x03 && s == 0x01 && p == 0x01)
        return "hid-keyboard";
    if (c == 0x03 && s == 0x01 && p == 0x02)
        return "hid-mouse";
    if (c == 0x03)
        return "hid";
    if (c == 0xFF && s == 0x5D && p == 0x01)
        return "xbox360";
    if (c == 0xFF && s == 0x47 && p == 0xD0)
        return "xbox-gip";
    if (c == 0x08 && s == 0x06 && p == 0x50)
        return "storage";
    if (c == 0x08)
        return "storage-other";             /* (UFI floppies, SFF-8070i, CBI: not done) */
    return "other";
}

/* (U10) What parse_config fills, emptied for another configuration's */
static void parse_clear(struct usb_dev *d)
{
    d->config = d->nif = d->iclass = d->isub = d->iproto = d->ifnum = 0;
    d->hid_rlen = 0;
    d->ep_in = d->ep_in_maxp = d->ep_in_ival = d->ep_out = d->ep_out_maxp = d->ep_bin = d->ep_bout = 0;
    d->ep_bin_maxp = d->ep_bout_maxp = 0;
    d->ecm_mac = d->ecm_data_if = d->ecm_data_alt = 0;
    d->ecm_maxseg = 0;
}

/* (U10) A CDC-ECM network function in the configuration parse_config read: its Ethernet descriptor and bulk pair */
static int is_ecm(const struct usb_dev *d)
{
    return d->iclass == 0x02 && d->isub == 0x06 && d->ecm_mac && d->ep_bin && d->ep_bout;
}

/* The configuration's interface number `want` (counting each interface's alternate setting 0 only, from 0): its
   class, a HID one's report length, its first interrupt IN and OUT endpoints; and how many interfaces there are. */
static void parse_config(struct usb_dev *d, const u8 *c, u32 len, u32 want)
{
    u32 at = 0, ifaces = 0;
    int mine = 0, data = 0;                     /* (data: a CDC data interface after the wanted communication one,
                                                   whose bulk endpoints are the line's: U9's CDC-ACM) */
    while (at + 2 <= len && c[at] >= 2 && at + c[at] <= len) {
        if (c[at + 1] == 2 && c[at] >= 9) {                         /* configuration */
            d->config = c[at + 5];
        } else if (c[at + 1] == 4 && c[at] >= 9) {                  /* interface */
            data = !d->ep_bin && c[at + 5] == 0x0A && ifaces > want && d->iclass == 0x02
                   && ((d->isub == 0x02 && c[at + 3] == 0) || d->isub == 0x06);
            if (data && d->isub == 0x06)        /* (ECM's data interface: its bulk endpoints in a later setting) */
                d->ecm_data_if = c[at + 2], d->ecm_data_alt = c[at + 3];
            mine = 0;
            if (c[at + 3] == 0) {                                   /* (alternate setting 0) */
                if (ifaces == want) {
                    d->iclass = c[at + 5], d->isub = c[at + 6], d->iproto = c[at + 7];
                    d->ifnum = c[at + 2];
                    mine = 1;
                }
                ifaces++;
            }
        } else if (c[at + 1] == 0x24 && c[at] >= 13 && mine && c[at + 2] == 0x0F) {    /* ECM: Ethernet's */
            d->ecm_mac = c[at + 3], d->ecm_maxseg = (u16)(c[at + 8] | c[at + 9] << 8);
        } else if (c[at + 1] == 0x21 && c[at] >= 9 && mine && c[at + 6] == 0x22) {   /* HID: its report */
            d->hid_rlen = (u16)(c[at + 7] | c[at + 8] << 8);
        } else if (c[at + 1] == 5 && c[at] >= 7 && (mine || data) && (c[at + 3] & 3) == 2) {  /* endpoint: bulk */
            if (c[at + 2] & 0x80) {
                if (!d->ep_bin)
                    d->ep_bin = c[at + 2], d->ep_bin_maxp = (u16)((c[at + 4] | c[at + 5] << 8) & 0x7FF);
            } else if (!d->ep_bout) {
                d->ep_bout = c[at + 2], d->ep_bout_maxp = (u16)((c[at + 4] | c[at + 5] << 8) & 0x7FF);
            }
        } else if (c[at + 1] == 5 && c[at] >= 7 && mine && (c[at + 3] & 3) == 3) {     /* endpoint: interrupt */
            if (c[at + 2] & 0x80) {
                if (!d->ep_in)
                    d->ep_in = c[at + 2], d->ep_in_maxp = c[at + 4], d->ep_in_ival = c[at + 6];
            } else if (!d->ep_out) {
                d->ep_out = c[at + 2], d->ep_out_maxp = c[at + 4];
            }
        }
        at += c[at];
    }
    d->nif = (u8)ifaces;
}

static void fail(const struct usb_dev *d, const char *step, u32 status);
static char *loc(const struct usb_dev *d, char *b);

/* ---- interrupt IN pipes: one TD a pipe, hung from its QH, which the frames of its period pass (the controller
   retries a NAKed TD at each, so a device is asked once in its interval: pipe_link); re-armed with the data toggle
   flipped each time it has brought a report */

/* (The pipes' periods.) A pipe's QH is linked behind the skeleton QH of its period, the largest power of 2 frames
   (32 at most) not above its endpoint's interval, and so asked once in that many frames, as other systems' drivers
   ask it, not in every frame. Frame f's entry is the skeleton at the largest period dividing f; each skeleton QH's
   next is the next shorter period's, the 1-frame one's the control QH, and a pipe's next is what its skeleton's
   was: links only ever point to a shorter period, so a QH linked or unlinked while the controller walks the
   schedule never makes a loop. Before this every pipe was asked every frame: the owner's wired Xbox 360 pad
   (interval 4) went quiet after its start-up reports on one start in two, on bench A (2026-12-07). */
#define SKEL 6

static u32 pipe_level(const struct usb_dev *d)
{
    u32 ival = d->ep_in_ival ? d->ep_in_ival : 1, lvl = 0;
    while (lvl + 1 < SKEL && (2u << lvl) <= ival)
        lvl++;
    return lvl;
}

static void pipe_unlink(struct hc *h, u32 k)
{
    u32 lvl = h->pipe_lvl[k], me = PHYS(h, &h->qh_int[k]) | UHCI_LP_Q, first = PHYS(h, h->qh_int);
    volatile u32 *at;
    if (lvl == 0xFF)
        return;
    at = &h->qh_skel[lvl].head;
    while (*at != me) {                         /* (its level's pipes, until the next skeleton QH) */
        u32 next = *at & ~0xFu, i = (next - first) / (u32)sizeof(struct uhci_qh);
        if (next < first || i >= NPIPE)
            break;
        at = &h->qh_int[i].head;
    }
    if (*at == me)
        *at = h->qh_int[k].head;
    h->pipe_lvl[k] = 0xFF;
}

static void pipe_link(struct hc *h, u32 k, u32 lvl)
{
    if (h->pipe_lvl[k] == lvl)
        return;
    pipe_unlink(h, k);
    h->qh_int[k].head = h->qh_skel[lvl].head;   /* (its next first: then the skeleton's next is it) */
    h->qh_skel[lvl].head = PHYS(h, &h->qh_int[k]) | UHCI_LP_Q;
    h->pipe_lvl[k] = (u8)lvl;
}

static void uhci_intr_arm(struct hc *h, struct usb_dev *d)
{
    u32 k = d->pipe - 1u;
    struct uhci_td *t = &h->td_int[k];
    t->link = UHCI_LP_T;
    t->buf = PHYS(h, h->int_buf + k * 64);
    t->token = USB_PID_IN | (u32)d->addr << 8 | (u32)(d->ep_in & 0xF) << 15 | (u32)(d->toggle & 1) << 19
               | ((u32)(d->ep_in_maxp ? d->ep_in_maxp - 1 : 0x7FF) & 0x7FF) << 21;
    t->ctrl = UHCI_TD_ACTIVE | UHCI_TD_CERR3 | UHCI_TD_IOC | (d->low ? UHCI_TD_LS : 0);   /* (IOC: U8) */
    h->qh_int[k].elem = PHYS(h, t);
    pipe_link(h, k, pipe_level(d));
}

static int uhci_intr_done(struct hc *h, struct usb_dev *d, const u8 **r, u32 *len, u32 *status)
{
    u32 c = h->td_int[d->pipe - 1].ctrl;
    if (c & UHCI_TD_ACTIVE)
        return 0;
    if (c & UHCI_TD_ERRORS) {
        *status = c;
        return -1;
    }
    *r = h->int_buf + (d->pipe - 1) * 64;
    *len = UHCI_TD_ACTLEN(c);
    d->toggle ^= 1;
    return 1;
}

static void uhci_intr_off(struct hc *h, struct usb_dev *d)
{
    h->qh_int[d->pipe - 1].elem = UHCI_LP_T;
    pipe_unlink(h, d->pipe - 1u);
}

/* One report out (the pipe's slot's TD and buffer, while its IN is not armed: the Xbox One pad's power-on), 100 ms
   at most: 0, or -1 (status: the TD's). */
static int uhci_intr_out(struct hc *h, struct usb_dev *d, const u8 *data, u32 len, u32 *status)
{
    struct uhci_td *t = &h->td_int[d->pipe - 1];
    u32 t0 = timer_ticks();
    if (!len || len > 64)
        return -1;
    memcpy(h->int_buf + (d->pipe - 1) * 64, data, len);
    t->link = UHCI_LP_T;
    t->buf = PHYS(h, h->int_buf + (d->pipe - 1) * 64);
    t->token = USB_PID_OUT | (u32)d->addr << 8 | (u32)(d->ep_out & 0xF) << 15 | (u32)(d->toggle_out & 1) << 19
               | (len - 1) << 21;
    t->ctrl = UHCI_TD_ACTIVE | UHCI_TD_CERR3 | UHCI_TD_IOC;
    h->qh_int[d->pipe - 1].elem = PHYS(h, t);
    pipe_link(h, d->pipe - 1u, pipe_level(d));  /* (its QH in the schedule before its pipe is armed: the pad's LEDs) */
    for (;;) {
        u32 gen = usb_gen();
        if (!(t->ctrl & UHCI_TD_ACTIVE) || timer_ticks() - t0 >= 100)
            break;
        doze(h, gen, 1);
    }
    h->qh_int[d->pipe - 1].elem = UHCI_LP_T;
    if (t->ctrl & (UHCI_TD_ACTIVE | UHCI_TD_ERRORS)) {
        *status = t->ctrl;
        return -1;
    }
    d->toggle_out ^= 1;
    return 0;
}

/* (U9) A serial adapter's packet out from its second slot (k): the slot's TD and buffer, its QH asked every frame
   while the TD is active (a NAK leaves it active: the adapter's buffer full, asked again next frame). */
static void uhci_out_start(struct hc *h, struct usb_dev *d, u32 k, const u8 *data, u32 len)
{
    struct uhci_td *t = &h->td_int[k];
    memcpy(h->int_buf + k * 64, data, len);
    t->link = UHCI_LP_T;
    t->buf = PHYS(h, h->int_buf + k * 64);
    t->token = USB_PID_OUT | (u32)d->addr << 8 | (u32)(d->ep_out & 0xF) << 15 | (u32)(d->toggle_out & 1) << 19
               | ((len ? len - 1 : 0x7FF) & 0x7FF) << 21;
    t->ctrl = UHCI_TD_ACTIVE | UHCI_TD_CERR3 | UHCI_TD_IOC | (d->low ? UHCI_TD_LS : 0);
    h->qh_int[k].elem = PHYS(h, t);
    pipe_link(h, k, 0);
}

static int uhci_out_done(struct hc *h, struct usb_dev *d, u32 k, u32 *status)
{
    u32 c = h->td_int[k].ctrl;
    if (c & UHCI_TD_ACTIVE)
        return 0;
    h->qh_int[k].elem = UHCI_LP_T;
    if (c & UHCI_TD_ERRORS) {
        *status = c;
        return -1;
    }
    d->toggle_out ^= 1;
    return 1;
}

/* (U9) A serial adapter's interrupt IN from its third slot (k): as out_start, an IN of its packet size at most. */
static void uhci_in_start(struct hc *h, struct usb_dev *d, u32 k)
{
    struct uhci_td *t = &h->td_int[k];
    u32 maxp = d->ep_iin_maxp && d->ep_iin_maxp < 64 ? d->ep_iin_maxp : 64;
    t->link = UHCI_LP_T;
    t->buf = PHYS(h, h->int_buf + k * 64);
    t->token = USB_PID_IN | (u32)d->addr << 8 | (u32)(d->ep_iin & 0xF) << 15 | (u32)(d->toggle3 & 1) << 19
               | ((maxp - 1) & 0x7FF) << 21;
    t->ctrl = UHCI_TD_ACTIVE | UHCI_TD_CERR3 | UHCI_TD_IOC | (d->low ? UHCI_TD_LS : 0);
    h->qh_int[k].elem = PHYS(h, t);
    pipe_link(h, k, 0);
}

static int uhci_in_done(struct hc *h, struct usb_dev *d, u32 k, const u8 **r, u32 *len, u32 *status)
{
    u32 c = h->td_int[k].ctrl;
    if (c & UHCI_TD_ACTIVE)
        return 0;
    h->qh_int[k].elem = UHCI_LP_T;
    if (c & UHCI_TD_ERRORS) {
        *status = c;
        return -1;
    }
    *r = h->int_buf + k * 64;
    *len = UHCI_TD_ACTLEN(c);
    d->toggle3 ^= 1;
    return 1;
}

static void uhci_out_off(struct hc *h, u32 k)
{
    h->qh_int[k].elem = UHCI_LP_T;
    pipe_unlink(h, k);
}

static void pipe_arm(struct hc *h, struct usb_dev *d) { h->ops->intr_arm(h, d); }

static void pipe_stop(struct hc *h, struct usb_dev *d)
{
    if (d->pipe) {
        h->ops->intr_off(h, d);
        d->pipe = 0;
    }
    if (d->pad) {
        pad_used[d->pad - 1] = 0;
        joy_pad(d->pad - 1, 0);
        d->pad = 0;
    }
}

/* A pad's report to the virtual game port: X and Y the left stick, the hat folded in; Z and Rz, else Rx and Ry,
   the right. */
static void pad_report(struct usb_dev *d, const u8 *r, u32 len)
{
    struct hid_pad_state s;
    struct joy_pad jp;
    const struct hid_pad *hp = &pads[d - dev];
    static const signed char hx[8] = { 0, 1, 1, 1, 0, -1, -1, -1 }, hy[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };
    if (hid_pad_read(hp, r, len, &s) != 0)
        return;
    jp.lx = s.axis[0], jp.ly = s.axis[1];
    if (s.hat < 8) {
        if (hx[s.hat])
            jp.lx = hx[s.hat] < 0 ? 0 : 255;
        if (hy[s.hat])
            jp.ly = hy[s.hat] < 0 ? 0 : 255;
    }
    if ((hp->axes & 0x24) == 0x24)              /* Z and Rz */
        jp.rx = s.axis[2], jp.ry = s.axis[5], jp.right = 1;
    else if ((hp->axes & 0x18) == 0x18)         /* Rx and Ry */
        jp.rx = s.axis[3], jp.ry = s.axis[4], jp.right = 1;
    else
        jp.rx = jp.ry = 128, jp.right = 0;
    jp.buttons = s.buttons;
    jp.guide = s.home;                          /* (D1: a HID pad's Home, the Guide's: its press the desktop's) */
    if (s.home && !d->guide)
        deskin_guide((u32)d->pad - 1);
    d->guide = s.home;
    joy_pad(d->pad - 1, &jp);
}

static void pipes_poll(struct hc *h)
{
    int i;
    for (i = 0; i < MAX_DEV; i++) {
        struct usb_dev *d = &dev[i];
        const u8 *r = 0;
        u32 c = 0, len = 0;
        int k;
        if (!d->used || !d->pipe || d->resting || d->held || &hc[d->hc_i] != h)
            continue;
        if (!(k = h->ops->intr_done(h, d, &r, &len, &c)))
            continue;
        if (k < 0) {                            /* (unplugged, or a stall: the port's change will tell) */
            /* (A device that stops answering: the Xbox 360 pad after its start-up reports, on one start in two,
               polled or not: CRC/timeout at its every poll, for good (bench A, 2026-12-07). The pipe was stopped
               after 20 errors running, 60 to 100 ms, and the pad was dead until unplugged. Now the first few are
               tried again at once, then once every 100 ms (resting: usb_thread re-arms it); after two seconds of
               nothing but errors a root port's device is dropped, and the scan resets its port and finds it again
               (three times a connection at most: tries), as a new start does; one behind a hub has its pipe stopped.
               An unplugged device's port change ends it first.) */
            char b[16];
            u32 now = timer_ticks();
            d->errors++;
            if (!d->err_run++) {                /* (err_run says a run is on: err_since is its start, as it is) */
                d->err_since = now;
                if (d->errors == 1)             /* (its root port's status too, UHCI's: a port the controller
                                                   disabled (PE 04h clear, PEC 08h set) times out every packet) */
                    kprintf("GLOS-USB port=%s pipe-error status=%08x portsc=%04x\n", loc(d, b), c,
                            h->ops == &uhci_ops && d->port ? port_read(h, d->port - 1) : 0);
            }
            if ((s32)(now - d->err_since) > 2 * 1024) {
                kprintf("GLOS-USB port=%s pipe-stopped errors=%u status=%08x portsc=%04x%s\n", loc(d, b), d->err_run,
                        c, h->ops == &uhci_ops && d->port ? port_read(h, d->port - 1) : 0, d->parent ? "" : " again=reset");
                if (!d->parent) {
                    detach(h, d->port - 1);
                    continue;
                }
                pipe_stop(h, d);
                continue;
            }
            if (d->err_run >= 8) {
                d->resting = 1;
                d->rearm_at = now + 102;
                continue;
            }
        } else {
            if (d->err_run) {                   /* (it answers again: said once, the run forgotten) */
                char b[16];
                kprintf("GLOS-USB port=%s pipe-recovered errors=%u ms=%u\n", loc(d, b), d->err_run,
                        (timer_ticks() - d->err_since) * 1000u / 1024u);
                d->err_run = 0;
                d->err_since = 0;
            }
            d->reports++;
            if (d->line && usbline_rx(d->line, r, len)) {  /* a serial adapter's bytes (U9) */
                d->held = 1;                    /* (no room for its next packet: asked again once read) */
                continue;
            }
            if (d->nports && len)               /* a hub's status pipe: a bit for each port that changed */
                d->hub_dirty = 1;
            if (d->kind == USB_KIND_MOUSE && len) {             /* (every report counts: no comparing) */
                int dx, dy, wh;
                u16 bt;
                if (d->mouse_desc) {
                    if (hid_mouse_read(&pads[i], r, len, &dx, &dy, &wh, &bt) == 0)
                        vkbc_mouse_wheel(dx, dy, wh, bt & 7);       /* (HID's wheel: positive away, up) */
                } else if (len >= 3) {
                    vkbc_mouse((signed char)r[1], (signed char)r[2], r[0] & 7);
                }
            } else if (d->kind == USB_KIND_KBD && len >= 8 && memcmp(r, last_report[i], 8)) {
                struct usbkbd_event ev[16];
                u32 k, n, rep = rep_code;
                n = usbkbd_diff(last_report[i], r, ev, 16, &rep);
                for (k = 0; k < n; k++)
                    vkbc_key(ev[k].code, ev[k].down);
                if (rep != rep_code)
                    rep_next = timer_ticks() + rep_delay;
                rep_code = rep;
                memcpy(last_report[i], r, 8);
            } else if (d->pad && (len != last_len[i] || memcmp(r, last_report[i], len))) {
                struct joy_pad jp;
                memcpy(last_report[i], r, len);
                last_len[i] = (u8)len;
                if (!d->kind)
                    pad_report(d, r, len);
                else {
                    int k = xpad_read(d->kind, r, len, &jp);
                    if (k >= 0) {                /* (the Guide's press, once: the desktop's, never the pad's) */
                        int g = d->kind == XPAD_GIP && k == 0 ? d->guide : jp.guide;
                        if (g && !d->guide)
                            deskin_guide((u32)d->pad - 1);
                        d->guide = (u8)g;
                    }
                    if (k == 0)
                        joy_pad(d->pad - 1, &jp);
                }
            }
        }
        pipe_arm(h, d);
    }
}

/* (2.46) The desktop's Guide button, until kernel/wm/deskin.c's is linked in: nothing. */
__attribute__((weak)) void deskin_guide(u32 pad) { (void)pad; }

/* A pipe slot on the device's controller: 0, or -1 if none is free. */
static int pipe_slot(struct usb_dev *d)
{
    int n, i, taken;
    for (n = 0; n < NPIPE; n++) {
        for (taken = 0, i = 0; i < MAX_DEV; i++)
            if (dev[i].used && dev[i].hc_i == d->hc_i
                && ((dev[i].pipe == n + 1 && &dev[i] != d) || dev[i].pipe2 == n + 1 || dev[i].pipe3 == n + 1))
                taken = 1;
        if (!taken)
            break;
    }
    if (n == NPIPE)
        return -1;
    d->pipe = (u8)(n + 1);
    d->toggle = 0;
    last_len[d - dev] = 0xFF;                   /* (the first report always goes on) */
    return 0;
}

/* A joystick pad and a pipe slot for a device: 0, or -1 if either is short. */
static int pad_take(struct usb_dev *d)
{
    int k;
    for (k = 0; k < JOY_PADS && pad_used[k]; k++) ;
    if (k == JOY_PADS || pipe_slot(d) != 0)
        return -1;
    pad_used[k] = 1;
    d->pad = (u8)(k + 1);
    return 0;
}

/* A boot keyboard or mouse (HID subclass 1). A keyboard: the boot protocol (SET_PROTOCOL 0: HID 1.11 appendix B's
   report), starting with nothing held, repeating as [input] says. A mouse: read by its report descriptor in the
   report protocol where it has one GLOS can read (a combined receiver's touchpad ignored SET_PROTOCOL 0 and kept its
   report ID first), else by its boot reports. Reports on a change only (SET_IDLE 0). */
static void boot_start(struct hc *h, struct usb_dev *d)
{
    u8 proto[8] = { 0x21, 0x0B, 0, 0, 0, 0, 0, 0 }, idle[8] = { 0x21, 0x0A, 0, 0, 0, 0, 0, 0 };
    u8 get[8] = { 0x81, 6, 0, 0x22, 0, 0, 0, 0 }, *buf;
    char v[16];
    u32 status = 0, got = 0;
    if (!d->ep_in || pipe_slot(d) != 0)
        return;
    proto[4] = idle[4] = get[4] = d->ifnum;
    d->kind = (u8)(d->iproto == 1 ? USB_KIND_KBD : USB_KIND_MOUSE);
    if (d->kind == USB_KIND_MOUSE && d->hid_rlen && d->hid_rlen <= 1024 && (buf = kmalloc(1024)) != 0) {
        get[6] = (u8)d->hid_rlen, get[7] = (u8)(d->hid_rlen >> 8);
        if (control(h, d->addr, d->maxp0, d->low, get, buf, &got, &status) == 0
            && hid_parse(buf, got, HID_WANT_MOUSE, &pads[d - dev]) == 0 && (pads[d - dev].axes & 3) == 3) {
            const struct hid_pad *m = &pads[d - dev];
            char b[16];
            d->mouse_desc = 1;
            proto[2] = 1;                       /* (the report protocol: the one its descriptor describes) */
            kprintf("GLOS-USB port=%s mouse report=%u x=%u/%u y=%u/%u wheel=%u/%u buttons=%x\n", loc(d, b),
                    m->report_id, m->axis[0].bit, m->axis[0].bits, m->axis[1].bit, m->axis[1].bits, m->wheel.bit,
                    m->wheel.bits, m->button_mask);
        }
        kfree(buf);
    }
    control(h, d->addr, d->maxp0, d->low, proto, 0, 0, &status);
    control(h, d->addr, d->maxp0, d->low, idle, 0, 0, &status);
    d->is = d->kind == USB_KIND_KBD ? "hid-keyboard" : "hid-mouse";
    if (d->kind == USB_KIND_KBD) {
        u8 b = vm_rd8(0x417);                   /* the BIOS's locks as they are: 10h Scroll, 20h Num, 40h Caps */
        kbd_leds(h, d, (u8)((b >> 5 & 1) | (b >> 6 & 1) << 1 | (b >> 4 & 1) << 2));
        memset(last_report[d - dev], 0, 8);
        last_len[d - dev] = 8;
        v[0] = 0;
        kcfg_get("input", "repeat_delay", v, sizeof v);
        if (v[0] >= '1' && v[0] <= '9') {
            u32 ms = 0;
            const char *c;
            for (c = v; *c >= '0' && *c <= '9'; c++)
                ms = ms * 10 + (u32)(*c - '0');
            rep_delay = ms * 1024 / 1000;
        }
        v[0] = 0;
        kcfg_get("input", "repeat_rate", v, sizeof v);
        if (v[0] >= '1' && v[0] <= '9') {
            u32 hz = 0;
            const char *c;
            for (c = v; *c >= '0' && *c <= '9'; c++)
                hz = hz * 10 + (u32)(*c - '0');
            if (hz)
                rep_every = 1024 / hz;
        }
    }
    pipe_arm(h, d);
}

/* A HID device that is a joystick or gamepad: its report descriptor read and parsed, its pipe started. */
static void hid_start(struct hc *h, struct usb_dev *d)
{
    u8 idle[8] = { 0x21, 0x0A, 0, 0, 0, 0, 0, 0 }, get[8] = { 0x81, 6, 0, 0x22, 0, 0, 0, 0 }, *buf;
    u32 got = 0, status = 0;
    int n;
    if (d->isub == 1 && (d->iproto == 1 || d->iproto == 2)) {
        boot_start(h, d);
        return;
    }
    if (!d->ep_in || !d->hid_rlen || d->hid_rlen > 1024)
        return;
    idle[4] = d->ifnum;                         /* SET_IDLE(0): reports on a change only (a stall is fine) */
    control(h, d->addr, d->maxp0, d->low, idle, 0, 0, &status);
    get[4] = d->ifnum;
    get[6] = (u8)d->hid_rlen, get[7] = (u8)(d->hid_rlen >> 8);
    if (!(buf = kmalloc(1024)))
        return;
    if (control(h, d->addr, d->maxp0, d->low, get, buf, &got, &status) != 0) {
        kfree(buf);
        fail(d, "report-descriptor", status);
        return;
    }
    n = hid_pad_parse(buf, got, &pads[d - dev]);
    kfree(buf);
    if (n != 0 || pad_take(d) != 0)
        return;
    d->is = "hid-pad";
    pipe_arm(h, d);
}

/* An Xbox pad: GIP's are silent until the power-on packet (docs/gamepad-j0/: 05 20 00 01 00) goes to their
   interrupt OUT endpoint; a 360's report at once. */
static void xbox_start(struct hc *h, struct usb_dev *d)
{
    static const u8 power_on[5] = { 0x05, 0x20, 0x00, 0x01, 0x00 };
    d->kind = (u8)(d->iproto == 0xD0 ? XPAD_GIP : XPAD_360);
    if (!d->ep_in || pad_take(d) != 0)
        return;
    if (d->kind == XPAD_GIP) {
        u32 st = 0;
        if (!d->ep_out) {
            pipe_stop(h, d);
            return;
        }
        if (h->ops->intr_out(h, d, power_on, sizeof power_on, &st) != 0) {
            fail(d, "power-on", st);
            pipe_stop(h, d);
            return;
        }
    }
    if (d->kind == XPAD_360 && d->ep_out) {
        /* (Its ring of lights told which player it is: 01h, 03h, then 06h-09h, players 1 to 4 lit steady, as other
           systems' drivers send when they open the pad. Without it the ring flashes "searching", and the owner's
           wired pad on bench A, after its five start-up reports, stopped answering its IN endpoint on one start in
           two for five seconds and more (2026-12-07). A refusal is logged; the pad goes on without it.) */
        u8 led[3] = { 0x01, 0x03, 0x06 };
        u32 st = 0;
        led[2] = (u8)(0x06 + ((d->pad - 1) & 3));
        if (h->ops->intr_out(h, d, led, sizeof led, &st) != 0)
            fail(d, "led", st);
    }
    d->is = d->kind == XPAD_GIP ? "xbox-gip-pad" : "xbox360-pad";
    pipe_arm(h, d);
}

/* (U9) A second pipe slot, a serial adapter's OUT (its IN's slot taken first): 0, or -1 if none is free. */
/* (a slot no device on d's controller has, d's own pipes included: its index, or -1) */
static int free_slot(struct usb_dev *d)
{
    int n, i, taken;
    for (n = 0; n < NPIPE; n++) {
        for (taken = d->pipe == n + 1 || d->pipe2 == n + 1 || d->pipe3 == n + 1, i = 0; i < MAX_DEV; i++)
            if (dev[i].used && dev[i].hc_i == d->hc_i
                && (dev[i].pipe == n + 1 || dev[i].pipe2 == n + 1 || dev[i].pipe3 == n + 1))
                taken = 1;
        if (!taken)
            return n;
    }
    return -1;
}

static int pipe2_slot(struct usb_dev *d)
{
    int n = free_slot(d);
    if (n < 0)
        return -1;
    d->pipe2 = (u8)(n + 1);
    d->toggle_out = 0;
    return 0;
}

/* (U9) A serial adapter (usbser.c's kinds): its bulk IN a pipe asked every frame, its bulk OUT a second slot, and a
   line of its own (usbline.c), USB1 to USB4. Not on a controller without the OUT ops (EHCI keeps no full-speed
   device). */
static void serial_start(struct hc *h, struct usb_dev *d, int i)
{
    char b[16];
    const char *why = 0;
    int kind = usbser_kind(d->vendor, d->product), line = 0;
    if (!kind)
        kind = usbser_kind_class(d->iclass, d->isub, d->iproto);  /* (CDC-ACM, any maker's) */
    d->is = usbser_is(kind);
    if (!h->ops->out_start)
        why = "controller";
    else if (!d->ep_bin || !d->ep_bout)
        why = "endpoints";
    else {
        u8 iin = 0, iin_maxp = 0;
        if (usbser_notifies(kind) && (d->ep_in & 0x80))     /* (its interrupt IN, kept before ep_in is the bulk
                                                   IN's: the line state's) */
            iin = d->ep_in, iin_maxp = d->ep_in_maxp;
        d->ep_in = d->ep_bin;
        d->ep_in_maxp = (u8)(d->ep_bin_maxp < 64 ? d->ep_bin_maxp : 64);
        d->ep_in_ival = 1;
        d->ep_out = d->ep_bout;
        d->ep_out_maxp = (u8)(d->ep_bout_maxp && d->ep_bout_maxp < 64 ? d->ep_bout_maxp : 64);
        if (pipe_slot(d) != 0 || pipe2_slot(d) != 0)
            why = "pipes";
        else {
            int n = iin && h->ops->in_start ? free_slot(d) : -1;
            if (n >= 0)                         /* (a third slot for it if one is free: the line works without, its
                                                   far side's lines then unknown) */
                d->ep_iin = iin, d->ep_iin_maxp = iin_maxp, d->toggle3 = 0, d->pipe3 = (u8)(n + 1);
            if (!(line = usbline_attach(i, kind, d->maxp0 == 64, d->ifnum, d->ep_in_maxp,
                                        (u32)d->hc_i << 16 | (u32)d->parent << 8 | (d->parent ? d->hport : d->port))))
                why = "lines";
        }
    }
    if (why) {
        d->pipe = d->pipe2 = d->pipe3 = 0;
        kprintf("GLOS-USB port=%s is=%s refused=%s\n", loc(d, b), d->is, why);
        return;
    }
    d->line = (u8)line;
    pipe_arm(h, d);
    kprintf("GLOS-USB port=%s is=%s line=USB%d%s\n", loc(d, b), d->is, line, d->pipe3 ? " state=int" : "");
}

/* (U10) A CDC-ECM network adapter: its streams on the controller (UHCI's: OHCI's and EHCI's next) and a card of its
   own for the network (usbnet.c). */
static void net_start_dev(struct hc *h, struct usb_dev *d, int i)
{
    char b[16];
    int n;

    d->is = usbnet_kind(d) == 2 ? "net-ax88179" : "net-ecm";
    if (!h->ops->stream_start || (usbnet_kind(d) == 2 && !h->ops->high)) {
        kprintf("GLOS-USB port=%s is=%s refused=%s\n", loc(d, b), d->is,
                h->ops->stream_start ? "high-speed-only ([usb] ehci = on)" : "controller");
        return;
    }
    if (!(n = usbnet_attach(i, d))) {
        kprintf("GLOS-USB port=%s is=net-ecm refused=card\n", loc(d, b));
        return;
    }
    d->net = (u8)n;
}

/* (U9) For usbline.c (usbhc.h): a device by its index, from the USB thread. */
static struct usb_dev *dev_at(int i) { return i >= 0 && i < MAX_DEV && dev[i].used ? &dev[i] : 0; }

int usb_dev_control(int i, const u8 setup[8], u8 *data)
{
    struct usb_dev *d = dev_at(i);
    u32 st, got;
    return d ? control(&hc[d->hc_i], d->addr, d->maxp0, d->low, setup, (setup[6] | setup[7]) ? data : 0, &got, &st)
             : -1;
}

int usb_dev_out_start(int i, const u8 *data, u32 len)
{
    struct usb_dev *d = dev_at(i);
    if (!d || !d->pipe2 || !len)
        return -1;
    if (len > d->ep_out_maxp)
        len = d->ep_out_maxp;
    hc[d->hc_i].ops->out_start(&hc[d->hc_i], d, d->pipe2 - 1u, data, len);
    return (int)len;
}

int usb_dev_stream_start(int i, int which, const u8 *data, u32 len)
{
    struct usb_dev *d = dev_at(i);
    return d && d->net && hc[d->hc_i].ops->stream_start ? hc[d->hc_i].ops->stream_start(&hc[d->hc_i], d, which, data, len)
                                                        : -1;
}

int usb_dev_stream_done(int i, int which, u8 *out, u32 room, u32 *got)
{
    struct usb_dev *d = dev_at(i);
    return d && d->net && hc[d->hc_i].ops->stream_done
               ? hc[d->hc_i].ops->stream_done(&hc[d->hc_i], d, which, out, room, got) : -1;
}

int usb_dev_stream_send(int i, const u8 *const *frame, const u16 *len, u32 n)
{
    struct usb_dev *d = dev_at(i);
    return d && d->net && hc[d->hc_i].ops->stream_send ? hc[d->hc_i].ops->stream_send(&hc[d->hc_i], d, frame, len, n)
                                                       : -1;
}

int usb_dev_in_start(int i)
{
    struct usb_dev *d = dev_at(i);
    if (!d || !d->pipe3 || !hc[d->hc_i].ops->in_start)
        return -1;
    hc[d->hc_i].ops->in_start(&hc[d->hc_i], d, d->pipe3 - 1u);
    return 0;
}

int usb_dev_in_done(int i, const u8 **r, u32 *len)
{
    struct usb_dev *d = dev_at(i);
    u32 st;
    return d && d->pipe3 ? hc[d->hc_i].ops->in_done(&hc[d->hc_i], d, d->pipe3 - 1u, r, len, &st) : -1;
}

int usb_dev_out_done(int i, u32 *status)
{
    struct usb_dev *d = dev_at(i);
    return d && d->pipe2 ? hc[d->hc_i].ops->out_done(&hc[d->hc_i], d, d->pipe2 - 1u, status) : -1;
}

void usb_dev_rearm(int i)
{
    struct usb_dev *d = dev_at(i);
    if (d && d->pipe && d->held) {
        d->held = 0;
        pipe_arm(&hc[d->hc_i], d);
    }
}

static void fail(const struct usb_dev *d, const char *step, u32 status)
{
    char b[16];
    kprintf("GLOS-USB port=%s error=%s status=%08x\n", loc(d, b), step, status);
}

/* Where a device is: its root port, then each hub port on the way ("2.3"). b: 16 bytes. */
static char *loc(const struct usb_dev *d, char *b)
{
    u32 n;
    if (d->owner && d->owner <= MAX_DEV) {      /* another interface: its device's place, then :its number */
        loc(&dev[d->owner - 1], b);
        n = (u32)strlen(b);
        if (n < 13)
            ksnprintf(b + n, 16 - n, ":%u", d->ifnum);
    } else if (d->parent && d->parent <= MAX_DEV) {
        loc(&dev[d->parent - 1], b);
        n = (u32)strlen(b);
        if (n < 13)
            ksnprintf(b + n, 16 - n, ".%u", d->hport);
    } else {
        ksnprintf(b, 16, "%u", d->port);
    }
    return b;
}

static void hub_start(struct hc *h, struct usb_dev *d);
static void hid_start(struct hc *h, struct usb_dev *d);

/* A device's HID interfaces after its first (the configuration in c): each an entry of its own, which shares the
   device's address and goes when it does, with a pipe of its own (a keyboard's, a mouse's, a pad's). */
static void more_interfaces(struct hc *h, int owner, const u8 *c, u32 len)
{
    u32 k;
    int i;
    char b[16];
    for (k = 1; k < dev[owner].nif && k < 4; k++) {
        struct usb_dev *e;
        for (i = 0; i < MAX_DEV && dev[i].used; i++) ;
        if (i == MAX_DEV)
            return;
        e = &dev[i];
        memset(e, 0, sizeof *e);
        e->hc_i = dev[owner].hc_i, e->port = dev[owner].port, e->parent = dev[owner].parent;
        e->hport = dev[owner].hport, e->low = dev[owner].low, e->addr = dev[owner].addr;
        e->maxp0 = dev[owner].maxp0, e->vendor = dev[owner].vendor, e->product = dev[owner].product;
        memcpy(e->maker, dev[owner].maker, sizeof e->maker);    /* (2.37: the device's own strings, its interface's too) */
        memcpy(e->name, dev[owner].name, sizeof e->name);
        e->owner = (u8)(owner + 1);
        parse_config(e, c, len, k);
        if (e->iclass != 0x03)
            continue;
        e->is = what(e);
        e->used = 1;
        hid_start(h, e);
        if (!e->pipe) {                         /* (nothing GLOS uses: a vendor's or a media keys' interface) */
            e->used = 0;
            continue;
        }
        kprintf("GLOS-USB port=%s if=%02x/%02x/%02x in=%02x/%u/%u is=%s\n", loc(e, b), e->iclass, e->isub,
                e->iproto, e->ep_in, e->ep_in_maxp, e->ep_in_ival, e->is);
    }
}

/* A device just reset on a port (a root port, or port hport of the hub parent - 1): its address, descriptors and
   configuration; then what it is gets started. Its index, or -1. */
/* ---- bulk transfers and mass-storage devices (U1: docs/v1/usb-storage.md). A device's disk is msc.c's, reached
   through these calls; its bulk transfers go on the controller's bulk QH, after the control one, a piece of up to
   BULK_BUF at a time from the block's buffer, polled a tick at a time as control transfers are. */

#define MAX_STORE 8                     /* (taken in turn: a slot whose letters GLOS's DOS may still hold, a stick
                                           pulled with a file open on it, is not given straight to the next one) */
struct store {
    u8 used, dev_i;                     /* dev_i: its device's index in dev[] */
    u8 letters;                         /* GLOS's DOS gave its volumes letters (U2) */
    struct dhandle *handle;             /* ... under this handle */
    struct hc *h;
    struct msc m;
    char where[32];                     /* its letters, as vdos_disk_attach said them ("D: E:") */
    u8 fails, dead;                     /* transfers failed running (each after the transport's 5 s); given up */
};
static struct store stores[MAX_STORE];
static u32 store_next;

/* What GLOS's DOS is given as a disk's ctx: a handle of the attach's own, never one a later stick gets (64 in a
   ring): letters still held after a stick was pulled (a file open there) then reach nothing, never the next
   stick in the same slot. */
struct dhandle {
    struct store *s;                    /* 0 once its stick has gone */
};
static struct dhandle handles[64];
static u32 nhandles;

/* (U10) a network adapter's streams' block: two QHs; the receive's STREAM_TDS TDs, the send's SEND_TDS (U10.5:
   STREAM_SENDS frames of STREAM_FRAME bytes in packets of 64, and a zero-length packet each); the receive's
   STREAM_BUF buffer, the send's STREAM_SENDS frames */
#define STREAM_TDS 40
#define SEND_TDS (STREAM_SENDS * (STREAM_FRAME / 64 + 1))
#define SPHYS(h, p) ((h)->stream_phys + (u32)((const u8 *)(p) - (h)->stream))
#define S_QH(h, w) ((struct uhci_qh *)((h)->stream + 32 * (w)))
#define S_TD(h, w) ((struct uhci_td *)((h)->stream + 64 + (w) * STREAM_TDS * 32))
#define S_BUF(h, w) ((h)->stream + 64 + (STREAM_TDS + SEND_TDS) * 32 + (w) * STREAM_BUF)
#define S_BYTES (64 + (STREAM_TDS + SEND_TDS) * 32 + STREAM_BUF + STREAM_SENDS * STREAM_FRAME)

/* The controller's bulk block made, its QH after the control one: 0, or -1 (no memory). */
static int uhci_bulk_ready(struct hc *h)
{
    if (h->bulk)
        return 0;
    if (!(h->bulk = dma_alloc((32 + BULK_TDS * 32 + BULK_BUF + 4095) / 4096, &h->bulk_phys)))
        return -1;
    h->qh_bulk = (struct uhci_qh *)h->bulk;     /* the QH at 0, the TDs at 32, the buffer after them */
    h->td_bulk = (struct uhci_td *)(h->bulk + 32);
    h->bulk_buf = h->bulk + 32 + BULK_TDS * 32;
    h->qh_bulk->head = h->stream ? SPHYS(h, h->stream) | UHCI_LP_Q : UHCI_LP_T;    /* (the streams after it: U10) */
    h->qh_bulk->elem = UHCI_LP_T;
    h->qh_ctrl->head = BPHYS(h, h->qh_bulk) | UHCI_LP_Q;
    return 0;
}

/* ---- (U10) a network adapter's streams: a QH each after the storage's (or the control one), STREAM_TDS TDs each
   and a STREAM_BUF buffer each, in a block of their own made at the first. Depth first: the controller takes as many
   of a stream's packets a frame as the bus has room for (a frame of 1514 bytes is 24 packets at full speed). */


static int stream_ready(struct hc *h)
{
    if (h->stream)
        return 0;
    if (!(h->stream = dma_alloc((S_BYTES + 4095) / 4096, &h->stream_phys)))
        return -1;
    S_QH(h, 0)->elem = S_QH(h, 1)->elem = UHCI_LP_T;
    S_QH(h, 1)->head = UHCI_LP_T;
    S_QH(h, 0)->head = SPHYS(h, S_QH(h, 1)) | UHCI_LP_Q;
    if (h->qh_bulk)                             /* (after the storage's queue, else after the control one) */
        h->qh_bulk->head = SPHYS(h, S_QH(h, 0)) | UHCI_LP_Q;
    else
        h->qh_ctrl->head = SPHYS(h, S_QH(h, 0)) | UHCI_LP_Q;
    return 0;
}

static int uhci_stream_start(struct hc *h, struct usb_dev *d, int which, const u8 *data, u32 len)
{
    struct uhci_td *t;
    u32 maxp = d->ep_bin_maxp, ep = (u32)d->ep_bin & 0xF, tog = d->tog_bin, n;

    (void)data;
    if (which != 0 || !maxp || !len || len > STREAM_BUF || stream_ready(h) != 0)
        return -1;
    t = S_TD(h, 0);
    if (!(n = uhci_bulk_tds(t, STREAM_TDS, SPHYS(h, t), 1, SPHYS(h, S_BUF(h, 0)), len, d->addr, ep, maxp, &tog)))
        return -1;
    h->stream_n[0] = n;
    S_QH(h, 0)->elem = SPHYS(h, t);
    return 0;
}

/* (U10.5) frames out, each its own transfer, depth first one after another: the controller takes as many of their
   packets a frame as the bus has room for, and goes on to the next frame by itself. */
static int uhci_stream_send(struct hc *h, struct usb_dev *d, const u8 *const *frame, const u16 *len, u32 n)
{
    struct uhci_td *t;
    u32 maxp = d->ep_bout_maxp, ep = (u32)d->ep_bout & 0xF, tog = d->tog_bout, at[STREAM_SENDS], k, tds = 0, sum = 0;

    if (!maxp || !n || stream_ready(h) != 0)
        return -1;
    for (k = 0; k < n && k < STREAM_SENDS && len[k] <= STREAM_FRAME; k++) {
        u8 *b = S_BUF(h, 1) + k * STREAM_FRAME;
        memcpy(b, frame[k], len[k]);
        at[k] = SPHYS(h, b);
    }
    t = S_TD(h, 1);
    if (!(k = uhci_send_tds(t, SEND_TDS, SPHYS(h, t), at, len, k, d->addr, ep, maxp, &tog, &tds)))
        return -1;
    for (n = 0; n < k; n++)
        sum += len[n];
    h->stream_n[1] = tds;
    h->stream_len[1] = sum;
    S_QH(h, 1)->elem = SPHYS(h, t);
    return (int)k;
}

static int uhci_stream_done(struct hc *h, struct usb_dev *d, int which, u8 *out, u32 room, u32 *got)
{
    struct uhci_td *t;
    u32 n = h->stream_n[which], i, moved = 0, done = 0;
    int r = 0;

    if (!h->stream || !n)
        return -1;
    t = S_TD(h, which);
    for (i = 0; i < n; i++) {
        u32 c = t[i].ctrl;

        if (c & UHCI_TD_ACTIVE)
            return 0;                           /* (still going: a receive waits for the device's next frame) */
        if (c & UHCI_TD_ERRORS) {
            r = -1;
            break;
        }
        moved += UHCI_TD_ACTLEN(c);
        done = i + 1;
        if (which == 0 && UHCI_TD_ACTLEN(c) < (((t[i].token >> 21) + 1) & 0x7FFu))
            break;                              /* (a short packet: the frame's end) */
    }
    S_QH(h, which)->elem = UHCI_LP_T;
    h->stream_n[which] = 0;
    if (which == 0)
        d->tog_bin = (u8)((d->tog_bin + done) & 1);
    else
        d->tog_bout = (u8)((d->tog_bout + done) & 1);
    if (r == 0 && which == 0 && out)
        memcpy(out, S_BUF(h, 0), moved < room ? moved : room);
    *got = moved;
    return r == 0 ? 1 : -1;
}

static void uhci_stream_off(struct hc *h)
{
    if (!h->stream)
        return;
    S_QH(h, 0)->elem = S_QH(h, 1)->elem = UHCI_LP_T;
    h->stream_n[0] = h->stream_n[1] = 0;
}

/* A tick's wait in a transfer: on the VM's thread (GLOS's DOS reading the stick for a program) through
   vdos_disk_breathe, which lets the VM's own interrupts run first; on any other thread a sleep. */
void usb_nap(void)
{
    if (current == vm.thread)
        vdos_disk_breathe();
    else
        thread_sleep_until(timer_ticks() + 1);
}

/* ---- (U8) interrupts

   Each controller's completion interrupt (UHCI's IOC and short packet, OHCI's done queue, EHCI's USBINT) on its
   PCI line, through v86.c's chain of GLOS's handlers (step D2: the line may be shared with GLOS's other drivers
   and with DOS's devices; vm_irq_mine says which of its interrupts were USB's). The handler clears the causes and
   wakes whoever waits: the usb thread (a keyboard's, a mouse's or a pad's report in a pipe) and a transfer's
   waiter. Before this the thread looked at its pipes every 2 ms, and a transfer at its TDs every tick. A wait
   still ends after USB_DOZE ticks at most: a cause that doesn't interrupt (an EHCI transfer that came in short
   before its last qTD) is found then. A controller whose interrupt never comes is polled again (irq_check). */
#define USB_DOZE 4                      /* ticks */
static struct waitq usb_q = WAITQ("usb");
static volatile u32 usb_gen_n;          /* the controllers' interrupts taken, and pokes */
static volatile u8 vm_naps;             /* the VM's thread in a transfer's wait: its own wait queue woken too */

u32 usb_gen(void) { return usb_gen_n; }

static void usb_poke(void)              /* the thread looks again now: something for it that is no interrupt */
{
    u32 f = irq_save();
    usb_gen_n++;
    thread_wake(&usb_q);
    irq_restore(f);
}

void usb_poke_thread(void) { usb_poke(); }

static void usb_irq(struct trapframe *tf)
{
    int i, mine = 0;
    (void)tf;
    for (i = 0; i < nhc; i++)
        if (hc[i].irq_on && hc[i].ops->intr(&hc[i], 1)) {
            hc[i].irqs++;
            vm_irq_mine(hc[i].pci->irq);
            mine = 1;
        }
    if (mine) {
        usb_gen_n++;
        thread_wake(&usb_q);
        if (vm_naps)
            thread_wake(&vm.waitq);
    }
}

/* A wait in a transfer for its controller (as usb_nap: on the VM's thread, its own interrupts first), or with
   plain set (UHCI's control transfers and reports out, which slept a tick on any thread), a sleep alone. */
static void doze(struct hc *h, u32 gen, int plain)
{
    u32 f, until;
    if (!h->irq_on || leaving) {
        if (plain)
            thread_sleep_until(timer_ticks() + 1);
        else
            usb_nap();
        return;
    }
    if (current == vm.thread && !plain) {       /* (GLOS's DOS reading a stick for a program: vdos_disk_breathe,
                                                   which the controller's interrupt now ends too) */
        vm_naps++;
        if (usb_gen_n == gen)
            vdos_disk_breathe();
        vm_naps--;
        return;
    }
    f = irq_save();
    until = timer_ticks() + USB_DOZE;
    if (usb_gen_n == gen)
        thread_wait(&usb_q, until ? until : 1);
    irq_restore(f);
}

void usb_doze(struct hc *h, u32 gen) { doze(h, gen, 0); }

/* A controller whose interrupt doesn't come: its causes still set at three looks running, 100 ms apart (its
   handler clears them at once), with none of its interrupts taken between them: its line masked (a storm's guard),
   routed elsewhere or nowhere. Polled from then on, its interrupts off (not left asserting a line others share).
   (Causes set at a look are not enough: a line shared with a device DOS keeps stays masked until DOS's EOI, and a
   busy controller's next completion is often there first. EHCI on p4cuda's line 5 and the T42's line 11, both
   2026-12-15: heard 1333 and 692 times, then called not heard under a network adapter's and a stick's traffic.) */
static void irq_check(struct hc *h)
{
    if (h->died && !h->died_said) {             /* (its interrupt's handler noted it; the log is the thread's) */
        h->died_said = 1;
        kprintf("GLOS-USB hc=%s error=stopped (its own fatal error: its devices wait in vain)\n", h->ops->name);
    }
    if (!h->irq_on)
        return;
    if (!h->ops->intr(h, 0) || h->irqs != h->irqs_looked) {
        h->irq_stale = 0;
        h->irqs_looked = h->irqs;
        return;
    }
    if (++h->irq_stale < 3)
        return;
    h->irq_on = 0;
    h->ops->intr_on(h, 0);
    h->ops->intr(h, 1);
    kprintf("GLOS-USB irq=off hc=%s line=%u why=not-heard irqs=%u\n", h->ops->name, h->pci->irq, h->irqs);
}

/* Lines whose handlers are the kernel's own, not v86.c's chain: 0 the timer's, 2 the cascade, 8 the clock's
   (timer.c); vm_claim_irq refuses them. A controller there is polled. (1 and 12, the keyboard controller's, are
   shared: since main 8f38a8bc a claim there puts vkbc's handler first in the chain. 86Box's bf6 has its UHCI on
   12, the PS/2 mouse's.) */
#define LINES_NOT 0x0105u

/* Each controller's interrupt on, its line taken into the chain first (dev.c's rule before it, as a network
   card's: a DOS device on the line made quiet, or given the line's interrupts too): not with no line (0 or above
   15) or a line of LINES_NOT, nor with [usb] irq = off (polled, as before U8). */
static void irq_start(void)
{
    char v[8], with[12];
    int i, off;
    v[0] = 0;
    kcfg_get("usb", "irq", v, sizeof v);
    off = !strcmp(v, "off");
    for (i = 0; i < nhc; i++) {
        struct hc *h = &hc[i];
        u32 irq = h->pci->irq;
        if (!h->ops->intr || off || irq == 0 || irq >= 16 || (LINES_NOT >> irq & 1)) {
            kprintf("GLOS-USB irq=polled hc=%s line=%u why=%s\n", h->ops->name, irq,
                    off ? "config" : !h->ops->intr ? "none" : irq == 0 || irq >= 16 ? "no-line" : "kernel-line");
            continue;
        }
        dev_take_line(h->pci, with, sizeof with);
        h->ops->intr(h, 1);                     /* (causes left from before: cleared) */
        vm_claim_irq((int)irq, usb_irq);
        h->irq_on = 1;
        h->ops->intr_on(h, 1);
        kprintf("GLOS-USB irq=%u hc=%s\n", irq, h->ops->name);
    }
}

/* One piece, n bytes (at most BULK_BUF) from or into the block's buffer: 0 (got: the bytes moved; a short IN
   packet ends it early), MSC_STALL, or -1 (another error, or nothing for five seconds). The endpoint's toggle
   moves on by the packets done. */
static u32 relinks;                             /* the bulk QH's stale element put right (uhci_bulk) */

/* A bulk transfer out of time (5 s) with a TD still active and no error (the T42's full-speed stick, 2026-12-15:
   sustained 4 KB writes, ten of these, 5 s each): the TD it stopped at, the QH's element, the controller's state and
   the device's root port, the first few times. A TD still active with its error count whole and the QH's element on
   it: the device NAKing for ever; the controller halted, the frame number standing or the QH's element elsewhere:
   the schedule no longer running it. */
static void bulk_stuck(struct hc *h, struct usb_dev *d, int in, u32 i, u32 cnt, u32 done, u32 moved)
{
    static u32 said;
    u32 c = i < cnt ? h->td_bulk[i].ctrl : 0, tok = i < cnt ? h->td_bulk[i].token : 0, f0, f1;
    if (said >= 12)
        return;
    said++;                                     /* (relinks: the stale elements put right so far, above) */
    f0 = inw((u16)(h->io + FRNUM)) & 0x7FF;
    {                                           /* (the second 2 ms or more later: a frame number standing is a stopped
                                                   schedule, the same one read twice a moment apart is not) */
        u32 t = timer_ticks();
        while (timer_ticks() - t < 3)
            (void)inb(0x80);
    }
    f1 = inw((u16)(h->io + FRNUM)) & 0x7FF;
    kprintf("GLOS-USB bulk-stuck hc=%s addr=%u %s td=%u/%u done=%u moved=%u ctrl=%08x (act=%u cerr=%u actlen=%u) "
            "token=%08x elem=%08x td_phys=%08x sts=%04x cmd=%04x frnum=%03x,%03x port=%u hub=%u.%u portsc=%04x "
            "relinks=%u\n",
            h->ops->name, d->addr, in ? "in" : "out", i, cnt, done, moved, c, (c & UHCI_TD_ACTIVE) != 0,
            (c >> 27) & 3, UHCI_TD_ACTLEN(c), tok, h->qh_bulk->elem, i < cnt ? BPHYS(h, &h->td_bulk[i]) : 0,
            inw((u16)(h->io + USBSTS)), inw((u16)(h->io + USBCMD)), f0, f1, d->port, d->parent, d->hport,
            !d->parent && d->port ? port_read(h, d->port - 1) : 0, relinks);
}

/* (2026-12-15) The bulk QH's element found terminated with a TD of ours still active, and pointed at it again. The
   controller writes a TD's status back before it writes the QH's element (the TD's link), and a transfer ends here as
   soon as its last TD's status says so: the next one's TDs linked at once could have the previous one's element
   write-back (its last TD's link, T) land after them, the QH stopped with them never run (the T42's ICH4 under a
   stick's sustained 4 KB writes, ROSS's capture: `in td=0/8 done=0 ... elem=00000001`, then a 5 s timeout; QEMU
   writes both at once). The element is read before the TD: the controller terminates it only after that TD's
   status is written, so an element seen terminated with the TD read active after it is the stale one, never this
   TD's own end. Linux's uhci-hcd fixes a stopped QH likewise (a behaviour reference only). */
static int uhci_bulk(struct hc *h, struct usb_dev *d, int in, u32 n, u32 *got)
{
    u32 maxp = in ? d->ep_bin_maxp : d->ep_bout_maxp, ep = (u32)(in ? d->ep_bin : d->ep_bout) & 0xF;
    u8 *tog = in ? &d->tog_bin : &d->tog_bout;
    u32 t = *tog, cnt, i, moved = 0, done = 0, t0 = timer_ticks();
    int r = 0, end = 0;
    cnt = uhci_bulk_tds(h->td_bulk, BULK_TDS, BPHYS(h, h->td_bulk), in, BPHYS(h, h->bulk_buf), n, d->addr, ep, maxp,
                        &t);
    if (!cnt)
        return -1;
    h->qh_bulk->elem = BPHYS(h, h->td_bulk);    /* (the controller takes it from the next frame on) */
    while (!end) {
        u32 gen = usb_gen();
        for (i = done; i < cnt; i++) {
            u32 c = h->td_bulk[i].ctrl;
            if (c & UHCI_TD_ACTIVE)
                break;
            if (c & UHCI_TD_ERRORS) {
                r = c & UHCI_TD_STALLED ? MSC_STALL : -1;
                end = 1;
                break;
            }
            moved += UHCI_TD_ACTLEN(c);
            done = i + 1;
            if (in && UHCI_TD_ACTLEN(c) < (((h->td_bulk[i].token >> 21) + 1) & 0x7FFu)) {
                end = 1;                        /* a short packet: the device has no more */
                break;
            }
        }
        if (end || done == cnt)
            break;
        {                                       /* (the QH's element first, then the TD: see below) */
            u32 e = h->qh_bulk->elem;
            if ((e & UHCI_LP_T) && (h->td_bulk[done].ctrl & UHCI_TD_ACTIVE)) {
                h->qh_bulk->elem = BPHYS(h, &h->td_bulk[done]);
                relinks++;
            }
        }
        if (timer_ticks() - t0 > 5 * 1024) {
            bulk_stuck(h, d, in, i, cnt, done, moved);
            r = -1;
            break;
        }
        doze(h, gen, 0);
    }
    h->qh_bulk->elem = UHCI_LP_T;
    *tog = (u8)((*tog + done) & 1);
    *got = moved;
    return r;
}

static u32 usb_dev_id(const struct usb_dev *d, char *out, u32 room);

/* (U7) EJECT of a stick's drive, its volumes already given up and written out (vdos_disk_unmount): SCSI START STOP
   UNIT with LoEj set and Start clear, so that a stick that cares (its light, its write cache) knows it may go. A
   stick that refuses it is no harm: it was put away all the same. load: MOUNT n after an EJECT, the medium loaded
   again (LoEj and Start set): a stick or card reader that honoured the eject answers NOT READY until then, as
   QEMU's removable usb-storage does (GLOS's review, 2026-12-16). */
static void st_eject(void *ctx, int load)
{
    u8 cdb[6] = { 0x1B, 0, 0, 0, 0x02, 0 };
    struct store *s = ((struct dhandle *)ctx)->s;
    char b[16];
    u32 got = 0;
    int r;
    if (!s || !s->used)
        return;
    if (load)
        cdb[4] = 0x03;
    r = msc_command(&s->m, cdb, sizeof cdb, 0, 0, 0, &got);
    kprintf("GLOS-MSC port=%s %s r=%d\n", loc(&dev[s->dev_i], b), load ? "load" : "eject", r);
}

static int st_bulk(void *ctx, int in, void *buf, u32 len, u32 *got)
{
    struct store *s = ctx;
    struct hc *h = s->h;
    struct usb_dev *d = &dev[s->dev_i];
    u32 done = 0;
    int r = 0;
    *got = 0;
    if (!s->used || !d->used || d->store != (u8)(s - stores + 1))
        return -1;                              /* (it has gone) */
    if (s->dead)
        return -1;                              /* (given up: below) */
    take_lock(&h->bulk_busy, &h->bulk_q);
    while (done < len) {
        u32 n = len - done < BULK_BUF ? len - done : BULK_BUF, g = 0;
        if (!in)
            memcpy(h->bulk_buf, (u8 *)buf + done, n);
        r = h->ops->bulk(h, d, in, n, &g);
        if (in)
            memcpy((u8 *)buf + done, h->bulk_buf, g);
        done += g;
        if (r != 0 || g < n)
            break;                              /* (an error, a stall or a short packet ends the transfer) */
    }
    give_lock(&h->bulk_busy, &h->bulk_q);
    *got = done;
    /* (2026-12-15) A stick whose transfers fail three times running (no answer in the transport's 5 s, each time
       after the reset recovery) is given up: its commands fail at once from then on, so GLOS's DOS reports the drive
       not ready instead of retrying for ever with the system VM inside INT 13h meanwhile (the T42's full-speed stick,
       ROSS's capture: 1564 writes, a 10-minute COPY, the VM wedged until the stick was pulled). Pulled and put back,
       it is a new stick. A stall is an answer, not a failure. */
    if (r == 0 || r == MSC_STALL)
        s->fails = 0;
    else if (++s->fails >= 3 && !s->dead) {
        char b[16];
        s->dead = 1;
        kprintf("GLOS-MSC port=%s given-up failures=%u commands=%u resets=%u (pull it out and put it back)\n",
                loc(d, b), s->fails, s->m.commands, s->m.resets);
    }
    return r;
}

static int st_clear_halt(void *ctx, int in)
{
    struct store *s = ctx;
    struct usb_dev *d = &dev[s->dev_i];
    if (s->dead)
        return -1;
    u8 setup[8] = { 0x02, 0x01, 0, 0, 0, 0, 0, 0 };     /* CLEAR_FEATURE(ENDPOINT_HALT) to the endpoint */
    u32 status = 0;
    setup[4] = in ? d->ep_bin : d->ep_bout;
    if (in)
        d->tog_bin = 0;
    else
        d->tog_bout = 0;
    return control(s->h, d->addr, d->maxp0, d->low, setup, 0, 0, &status);
}

static int st_reset(void *ctx)
{
    struct store *s = ctx;
    struct usb_dev *d = &dev[s->dev_i];
    u8 setup[8] = { 0x21, 0xFF, 0, 0, 0, 0, 0, 0 };     /* Bulk-Only Mass Storage Reset, to the interface */
    u32 status = 0;
    if (s->dead)
        return -1;                              /* (given up: st_bulk) */
    setup[4] = d->ifnum;
    return control(s->h, d->addr, d->maxp0, d->low, setup, 0, 0, &status);
}

static void st_sleep(void *ctx, u32 ms)
{
    (void)ctx;
    wait_ms(ms);
}

static const struct msc_ops st_ops = { st_bulk, st_clear_halt, st_reset, st_sleep };

/* GLOS's DOS's calls for the disk (vdos_disk_attach's): 512-byte sectors from the disk's own LBA. 0, or not 0. */
static int st_read(void *ctx, unsigned long lba, unsigned char *buf, unsigned count)
{
    struct store *s = ((struct dhandle *)ctx)->s;
    return !s || !s->used || msc_read(&s->m, (u32)lba, buf, count) != 0;
}

static int st_write(void *ctx, unsigned long lba, const unsigned char *buf, unsigned count)
{
    struct store *s = ((struct dhandle *)ctx)->s;
    return !s || !s->used || msc_write(&s->m, (u32)lba, buf, count) != 0;
}

/* A mass-storage interface (08h, SCSI, Bulk-Only): its disk found out. */
static void storage_start(struct hc *h, int i)
{
    struct usb_dev *d = &dev[i];
    struct store *s;
    const char *why = "slots";
    char b[16];
    int k;
    for (k = 0; k < MAX_STORE; k++)             /* (in turn from the last given: see MAX_STORE) */
        if (!stores[(store_next + (u32)k) % MAX_STORE].used)
            break;
    if (k < MAX_STORE)
        k = (int)((store_next + (u32)k) % MAX_STORE), store_next = (u32)k + 1;
    if (k == MAX_STORE || !d->ep_bin || !d->ep_bout || !d->ep_bin_maxp || !d->ep_bout_maxp || h->ops->bulk_ready(h) != 0) {
        kprintf("GLOS-MSC port=%s refused why=%s\n", loc(d, b), k == MAX_STORE ? why : h->bulk ? "endpoints" : "memory");
        return;
    }
    s = &stores[k];
    memset(s, 0, sizeof *s);
    s->used = 1, s->h = h, s->dev_i = (u8)i;
    s->m.ops = &st_ops, s->m.ctx = s;
    d->store = (u8)(k + 1);
    d->tog_bin = d->tog_bout = 0;
    {                                           /* its maker's driver CD: switched to what it is (msc.c) */
        const char *to = 0;
        int sw = msc_switch(&s->m, d->vendor, d->product, &to);
        if (sw) {
            kprintf("GLOS-MSC port=%s id=%04x:%04x switch=%s%s\n", loc(d, b), d->vendor, d->product,
                    sw > 0 ? "sent to " : "failed for ", to);
            s->used = 0;
            d->store = 0;
            return;                             /* (it leaves the bus: found again as its other self) */
        }
    }
    if (msc_start(&s->m, &why) != 0) {
        kprintf("GLOS-MSC port=%s refused why=%s sense=%x/%02x/%02x commands=%u resets=%u\n", loc(d, b), why,
                s->m.sense_key, s->m.asc, s->m.ascq, s->m.commands, s->m.resets);
        s->used = 0;
        d->store = 0;
        return;
    }
    kprintf("GLOS-MSC port=%s ready vendor=\"%s\" product=\"%s\" rev=\"%s\" blocks=%u size=%u removable=%u\n",
            loc(d, b), s->m.vendor, s->m.product, s->m.rev, s->m.blocks, s->m.block_size, s->m.removable);
    {                                           /* (U2) its FAT volumes as drives in GLOS's own DOS */
        char msg[64];
        int n;
        msg[0] = 0;
        s->handle = &handles[nhandles++ % 64];
        s->handle->s = s;
        n = vdos_disk_attach(st_read, st_write, s->handle, s->m.blocks, msg, sizeof msg);
        if (n > 0) {
            char id[24];
            s->letters = 1;
            ksnprintf(s->where, sizeof s->where, "%s", msg);
            usb_dev_id(d, id, sizeof id);       /* (U7, API 2.35: DRIVES' device; EJECT's START STOP UNIT) */
            vdos_disk_set_device(s->handle, id);
            vdos_disk_set_eject(s->handle, st_eject);
        }
        kprintf("GLOS-MSC port=%s %s %s\n", loc(d, b), n > 0 ? "drives" : n == 0 ? "no-volume" : "no-drives",
                msg[0] ? msg : "-");
    }
}

static int enumerate(struct hc *h, int root, int parent, int hport, int low)
{
    struct usb_dev *d;
    u8 buf[256];
    u32 got = 0, status = 0, total, nconf;
    int i;
    char b[16];
    u8 s_addr[8] = { 0x00, 5, 0, 0, 0, 0, 0, 0 }, s_conf[8] = { 0x00, 9, 0, 0, 0, 0, 0, 0 };

    for (i = 0; i < MAX_DEV && dev[i].used; i++) ;
    if (i == MAX_DEV) {
        kprintf("GLOS-USB port=%d error=devices status=%08x\n", root + 1, MAX_DEV);
        return -1;
    }
    d = &dev[i];
    memset(d, 0, sizeof *d);
    d->hc_i = (u8)(h - hc);
    d->port = (u8)(root + 1);
    d->parent = (u8)parent;
    d->hport = (u8)hport;
    d->low = (u8)low;
    /* The device descriptor's first read, at address 0. A full-speed device is asked for 64 bytes in packets of 64,
       as Windows asks, and the first packet it sends (8 bytes or more: its maxp0's worth, short of 64) ends the data
       stage; an 8-byte request in packets of 8 is the fallback, and a low-speed device's only way (its maxp0 is 8).
       The owner's ITE stick (048d:1167) answers 8 of 8 and then fails the transfer (status 00450007 on every try,
       every reset recovery, 2026-12-17 on t42pro): many full-speed sticks want the 64 first. */
    fail_td = -1;
    if (low || get_desc(h, 0, 64, low, 1, 0, 64, buf, &got, &status) != 0 || got < 8) {
        if (!low)       /* (td: UHCI's failed TD, 0 the setup stage's; -1 another controller's or none) */
            kprintf("GLOS-USB port=%d first=64 got=%u status=%08x td=%d: 8 next\n", root + 1, got, status, fail_td);
        got = 0;
        fail_td = -1;
        if (get_desc(h, 0, 8, low, 1, 0, 8, buf, &got, &status) != 0 || got < 8) {
            kprintf("GLOS-USB port=%d first=8 td=%d\n", root + 1, fail_td);
            fail(d, "device8", status);
            return -1;
        }
    }
    d->maxp0 = buf[7] ? buf[7] : 8;
    d->addr = next_addr;
    next_addr = (u8)(next_addr % 127 + 1);
    s_addr[2] = d->addr;
    if (control(h, 0, d->maxp0, low, s_addr, 0, 0, &status) != 0) {
        fail(d, "address", status);
        return -1;
    }
    wait_ms(2);                                 /* (SET_ADDRESS's recovery: 2 ms) */
    if (get_desc(h, d->addr, d->maxp0, low, 1, 0, 18, buf, &got, &status) != 0 || got < 18) {
        fail(d, "device", status);
        return -1;
    }
    d->vendor = (u16)(buf[8] | buf[9] << 8);
    d->product = (u16)(buf[10] | buf[11] << 8);
    d->release = (u16)(buf[12] | buf[13] << 8);
    d->dclass = buf[4], d->dsub = buf[5], d->dproto = buf[6];
    nconf = buf[17];
    {                                           /* (2.37, USB_LIST's maker and name: the Task Manager's and the Control
                                                   Panel's words where USBIDS.DAT doesn't know the device) */
        u8 im = buf[14], ip = buf[15];
        d->low = (u8)low;
        get_string(h, d, im, d->maker, sizeof d->maker);
        get_string(h, d, ip, d->name, sizeof d->name);
    }
    if (get_desc(h, d->addr, d->maxp0, low, 2, 0, 9, buf, &got, &status) != 0 || got < 9) {
        fail(d, "config9", status);
        return -1;
    }
    total = buf[2] | (u32)buf[3] << 8;
    if (total > sizeof buf)
        total = sizeof buf;
    if (get_desc(h, d->addr, d->maxp0, low, 2, 0, (u16)total, buf, &got, &status) != 0) {
        fail(d, "config", status);
        return -1;
    }
    parse_config(d, buf, got, 0);
    /* (U10) A network adapter that offers CDC-ECM only as a later configuration (its first RNDIS, 02h/02h/FFh, or its
       maker's own, FFh: QEMU's usb-net, Realtek's RTL8152/8153): that one, if one is; else the first as it was. */
    if (nconf > 1 && !is_ecm(d) && (d->iclass == 0xFF || (d->iclass == 0x02 && d->isub == 0x02 && d->iproto == 0xFF))) {
        u8 c2[256];
        u32 k, got2 = 0, total2;

        for (k = 1; k < nconf && k < 4; k++) {
            struct usb_dev t = *d;

            if (get_desc(h, d->addr, d->maxp0, low, 2, (u8)k, 9, c2, &got2, &status) != 0 || got2 < 9)
                break;
            total2 = c2[2] | (u32)c2[3] << 8;
            if (total2 > sizeof c2)
                total2 = sizeof c2;
            if (get_desc(h, d->addr, d->maxp0, low, 2, (u8)k, (u16)total2, c2, &got2, &status) != 0)
                break;
            parse_clear(&t);
            parse_config(&t, c2, got2, 0);
            if (is_ecm(&t)) {
                *d = t;
                memcpy(buf, c2, got2);
                got = got2;
                break;
            }
        }
    }
    if (h->ops->keeps && !h->ops->keeps(h, d)) {        /* (EHCI: anything but a high-speed disk to its companion) */
        kprintf("GLOS-USB port=%d speed=high id=%04x:%04x class=%02x/%02x/%02x if=%02x/%02x/%02x: to its companion\n",
                root + 1, d->vendor, d->product, d->dclass, d->dsub, d->dproto, d->iclass, d->isub, d->iproto);
        h->ops->give_away(h, root);
        return -1;
    }
    s_conf[2] = d->config;
    if (control(h, d->addr, d->maxp0, low, s_conf, 0, 0, &status) != 0) {
        fail(d, "configure", status);
        return -1;
    }
    d->is = what(d);
    d->used = 1;
    if (d->dclass == 0x09 || d->iclass == 0x09)
        hub_start(h, d);
    else if (d->iclass == 0x03)
        hid_start(h, d);
    else if (d->iclass == 0xFF && ((d->isub == 0x47 && d->iproto == 0xD0) || (d->isub == 0x5D && d->iproto == 0x01)))
        xbox_start(h, d);
    else if (usbser_kind(d->vendor, d->product) || usbser_kind_class(d->iclass, d->isub, d->iproto))
        serial_start(h, d, i);
    else if (usbnet_kind(d))
        net_start_dev(h, d, i);
    if (d->nports)
        kprintf("GLOS-USB port=%s speed=%s id=%04x:%04x is=hub ports=%u\n", loc(d, b), low ? "low" : h->ops->high ? "high" : "full",
                d->vendor, d->product, d->nports);
    else if (d->ep_in)
        kprintf("GLOS-USB port=%s speed=%s id=%04x:%04x class=%02x/%02x/%02x if=%02x/%02x/%02x in=%02x/%u/%u%s is=%s\n",
                loc(d, b), low ? "low" : h->ops->high ? "high" : "full", d->vendor, d->product, d->dclass, d->dsub, d->dproto, d->iclass,
                d->isub, d->iproto, d->ep_in, d->ep_in_maxp, d->ep_in_ival, d->ep_out ? " out=yes" : "", d->is);
    else
        kprintf("GLOS-USB port=%s speed=%s id=%04x:%04x class=%02x/%02x/%02x if=%02x/%02x/%02x is=%s\n", loc(d, b),
                low ? "low" : h->ops->high ? "high" : "full", d->vendor, d->product, d->dclass, d->dsub, d->dproto, d->iclass, d->isub,
                d->iproto, d->is);
    if (d->nif > 1 && !d->nports)               /* a combined keyboard and mouse's other interfaces: an entry each */
        more_interfaces(h, i, buf, got);
    if (d->is && !strcmp(d->is, "storage"))     /* (after its line: the disk's own come next) */
        storage_start(h, i);
    return i;
}

/* A device gone, and everything behind it if it is a hub. */
static void detach_dev(struct hc *h, int i)
{
    struct usb_dev *d = &dev[i];
    char b[16];
    int k;
    if (!d->used)
        return;
    for (k = 0; k < MAX_DEV; k++)
        if (dev[k].used && (dev[k].parent == i + 1 || dev[k].owner == i + 1))
            detach_dev(h, k);
    pipe_stop(h, d);
    if (d->pipe2) {                             /* (a serial adapter's OUT slot, and its line: U9) */
        h->ops->out_off(h, d->pipe2 - 1u);
        d->pipe2 = 0;
    }
    if (d->pipe3) {                             /* (... its interrupt IN's) */
        h->ops->out_off(h, d->pipe3 - 1u);
        d->pipe3 = 0;
    }
    if (d->net) {                               /* (a network adapter's streams, and its card: U10) */
        if (h->ops->stream_off)
            h->ops->stream_off(h);
        kprintf("GLOS-USB port=%s net=%u gone\n", loc(d, b), d->net);
        usbnet_detach(d->net);
        d->net = 0;
    }
    if (d->line) {
        kprintf("GLOS-USB port=%s line=USB%u gone\n", loc(d, b), d->line);
        usbline_detach(d->line);
        d->line = 0;
    }
    if (d->kind == USB_KIND_KBD) {              /* (its keys let go, so nothing stays held) */
        static const u8 none[8];
        struct usbkbd_event ev[16];
        u32 k, n = usbkbd_diff(last_report[i], none, ev, 16, 0);
        for (k = 0; k < n; k++)
            vkbc_key(ev[k].code, 0);
        rep_code = 0;
    }
    if (d->store) {                             /* pulled out: its letters answer "not ready" from here on, and
                                                   come free once nothing has a file open there (vdos_disk_gone) */
        struct store *s = &stores[d->store - 1];
        s->used = 0;
        if (s->handle)
            s->handle->s = 0;                   /* (its letters reach nothing from here on) */
        if (s->letters)
            vdos_disk_gone(s->handle);
        s->letters = 0;
        d->store = 0;
        kprintf("GLOS-MSC port=%s gone\n", loc(d, b));
    }
    kprintf("GLOS-USB port=%s gone\n", loc(d, b));
    if (d->parent && !d->owner && d->hport >= 1 && d->hport <= 8)
        dev[d->parent - 1].child[d->hport - 1] = 0;
    d->used = 0;
}

/* ---- root ports */

static int uhci_port_reset(struct hc *h, int p, int *low)
{
    u16 v;
    int i;
    v = port_read(h, p);                        /* the port reset: 50 ms (USB 1.1 §7.1.7.3, a root port's 50) */
    port_write(h, p, (u16)((v & PS_RW & ~PS_PE) | PS_PR));
    wait_ms(50);
    port_write(h, p, (u16)(port_read(h, p) & PS_RW & ~(PS_PR | PS_PE)));
    /* Enabled within microseconds of the reset's end, as Linux's uhci-hub.c (10 us): a disabled port carries no
       SOFs, and a device that sees 3 ms of idle bus suspends. wait_ms(1) here was 2-3 ticks and more: the owner's
       ITE stick (048d:1167) then never answered its first SETUP at full speed (2026-12-17, t42pro). */
    spin_us(20);
    for (i = 0; i < 10; i++) {                  /* enabled, its change bits cleared */
        v = port_read(h, p);
        if (!(v & PS_CCS))
            return -1;
        if (v & PS_PE)
            break;
        port_write(h, p, (u16)((v & PS_RW) | PS_PE | PS_CSC | PS_PEC));
        if (i)
            wait_ms(10);
        else
            spin_us(50);
    }
    if (!(port_read(h, p) & PS_PE)) {
        kprintf("GLOS-USB port=%d error=enable status=%08x\n", p + 1, port_read(h, p));
        return -1;
    }
    port_write(h, p, (u16)((port_read(h, p) & PS_RW) | PS_CSC | PS_PEC));
    *low = (port_read(h, p) & PS_LSDA) != 0;
    return 0;
}

static int uhci_port_changed(struct hc *h, int p)
{
    u16 v = port_read(h, p);
    if (!(v & PS_CSC))
        return 0;
    port_write(h, p, (u16)((v & PS_RW) | PS_CSC));
    return 1;
}

static int uhci_port_connected(struct hc *h, int p) { return (port_read(h, p) & PS_CCS) != 0; }

static void attach(struct hc *h, int p)
{
    int i, low = 0;
    if (h->ops->port_reset(h, p, &low) != 0)
        return;
    wait_ms(10);                                /* (the recovery a reset is owed) */
    if ((i = enumerate(h, p, 0, 0, low)) >= 0)
        h->port_dev[p] = (u8)(i + 1);
}

static void detach(struct hc *h, int p)
{
    if (h->port_dev[p]) {
        detach_dev(h, h->port_dev[p] - 1);
        h->port_dev[p] = 0;
    }
}

/* ---- hubs (USB 1.1 chapter 11): the hub descriptor (29h), each port powered (SET_FEATURE PORT_POWER), the status
   pipe (a bit for each port that changed) on one of the controller's pipes; on a change, each port's status
   (GET_STATUS: wPortStatus, wPortChange): a connect cleared and looked at, a reset (SET_FEATURE PORT_RESET, until
   C_PORT_RESET) and the device enumerated as a root port's is. A low-speed device behind a full-speed hub: UHCI's
   LS bit, and the controller sends the preamble. */

#define HUB_PORT_CONNECTION     0x0001
#define HUB_PORT_ENABLE         0x0002
#define HUB_PORT_LOW_SPEED      0x0200
#define HUB_PORT_HIGH_SPEED     0x0400
#define HUB_C_CONNECTION        0x0001
#define HUB_C_ENABLE            0x0002
#define HUB_C_OVER_CURRENT      0x0008
#define HUB_C_RESET             0x0010
#define FEAT_PORT_RESET         4
#define FEAT_PORT_POWER         8
#define FEAT_C_PORT_CONNECTION  16
#define FEAT_C_PORT_ENABLE      17
#define FEAT_C_PORT_OVER_CURRENT 19
#define FEAT_C_PORT_RESET       20

static int hub_feature(struct hc *h, struct usb_dev *d, int set, u32 feature, u32 port)
{
    u8 s[8] = { 0x23, (u8)(set ? 3 : 1), (u8)feature, 0, (u8)port, 0, 0, 0 };
    u32 st;
    return control(h, d->addr, d->maxp0, d->low, s, 0, 0, &st);
}

static int hub_status(struct hc *h, struct usb_dev *d, u32 port, u16 *status, u16 *change)
{
    u8 s[8] = { 0xA3, 0, 0, 0, (u8)port, 0, 4, 0 }, b[4];
    u32 got = 0, st;
    if (control(h, d->addr, d->maxp0, d->low, s, b, &got, &st) != 0 || got < 4)
        return -1;
    *status = (u16)(b[0] | b[1] << 8);
    *change = (u16)(b[2] | b[3] << 8);
    return 0;
}

static void hub_start(struct hc *h, struct usb_dev *d)
{
    u8 get[8] = { 0xA0, 6, 0, 0x29, 0, 0, 8, 0 }, buf[8];
    u32 got = 0, status = 0, k;
    if (control(h, d->addr, d->maxp0, d->low, get, buf, &got, &status) != 0 || got < 7) {
        fail(d, "hub-descriptor", status);
        return;
    }
    d->nports = (u8)(buf[2] > 8 ? 8 : buf[2]);
    for (k = 1; k <= d->nports; k++)
        hub_feature(h, d, 1, FEAT_PORT_POWER, k);
    wait_ms(buf[5] * 2u + 100);                 /* (bPwrOn2PwrGood, in 2 ms, then a connect's 100 ms) */
    d->is = "hub";
    d->hub_dirty = 1;                           /* (its ports looked at once, then on its status pipe's word) */
    if (d->ep_in && pipe_slot(d) == 0)
        pipe_arm(h, d);
}

static void hub_poll(struct hc *h, int hi)
{
    struct usb_dev *hub = &dev[hi];
    u32 p;
    int k, c;
    hub->hub_dirty = 0;
    for (p = 1; p <= hub->nports; p++) {
        u16 st, ch;
        if (hub_status(h, hub, p, &st, &ch) != 0)
            return;                             /* (the hub gone: its own port's change will say) */
        if (ch & HUB_C_CONNECTION) {
            hub_feature(h, hub, 0, FEAT_C_PORT_CONNECTION, p);
            if (hub->child[p - 1])
                detach_dev(h, hub->child[p - 1] - 1);
            hub->ctries[p - 1] = 0;
        }
        if (ch & HUB_C_ENABLE)
            hub_feature(h, hub, 0, FEAT_C_PORT_ENABLE, p);
        if (ch & HUB_C_OVER_CURRENT)
            hub_feature(h, hub, 0, FEAT_C_PORT_OVER_CURRENT, p);
        if (!(st & HUB_PORT_CONNECTION) || hub->child[p - 1] || hub->ctries[p - 1] >= 3)
            continue;
        hub->ctries[p - 1]++;
        wait_ms(100);                           /* (USB 1.1 §7.1.7.3: 100 ms for the power to settle) */
        hub_feature(h, hub, 1, FEAT_PORT_RESET, p);
        for (k = 0; k < 20; k++) {
            wait_ms(10);
            if (hub_status(h, hub, p, &st, &ch) == 0 && (ch & HUB_C_RESET))
                break;
        }
        hub_feature(h, hub, 0, FEAT_C_PORT_RESET, p);
        if (hub_status(h, hub, p, &st, &ch) != 0 || !(st & HUB_PORT_ENABLE)) {
            char b[16];
            kprintf("GLOS-USB port=%s.%u error=hub-reset status=%04x%04x\n", loc(hub, b), p, ch, st);
            continue;
        }
        if (h->ops->high && !(st & HUB_PORT_HIGH_SPEED)) {     /* (U10: a high-speed hub EHCI kept, with a full- or
                                                   low-speed device on it: that needs split transactions, which GLOS
                                                   hasn't; the hub's root port to its companion, where the hub and
                                                   all on it come again at full speed, as before EHCI kept hubs) */
            char b[16];
            int root = hub->port - 1;
            kprintf("GLOS-USB port=%s.%u speed=%s behind a high-speed hub: the hub to its companion\n", loc(hub, b), p,
                    st & HUB_PORT_LOW_SPEED ? "low" : "full");
            detach(h, root);
            if (h->ops->give_away)
                h->ops->give_away(h, root);
            return;
        }
        wait_ms(10);
        if ((c = enumerate(h, hub->port - 1, hi + 1, (int)p, (st & HUB_PORT_LOW_SPEED) != 0)) >= 0)
            hub->child[p - 1] = (u8)(c + 1);
    }
}

/* (2026-12-31, for C3: usbidle.h) A controller GLOS keeps with nothing on its ports a second: its schedule stopped
   (else it reads memory every frame, and every idle is C2 for a bus master: power_idle_c3); something there now,
   on a root port (whether its device is yet found, is being found, or failed to be) or as a device of it (a
   hub's child, a stick: a disk mounted or not), or one of its transfers going: started again. From the thread's
   look at the ports every 100 ms, before it looks for what connected: a device's 100 ms settle and its port's
   reset come after the start, as ever. hc[] holds only controllers GLOS took and drives (one left to DOS, by
   [devices] or to the BIOS for a stick it started from, is never in it, and none goes back while GLOS runs: an
   EHCI's pci keeper isn't marked, so that's not asked); one that died is left as it is. */
static int hc_busy(struct hc *h, int i)
{
    int p, k;
    if (h->ctrl_busy || h->bulk_busy)
        return 1;
    for (p = 0; p < h->ports && p < MAX_PORTS; p++)
        if (h->port_dev[p] || h->ops->port_connected(h, p))
            return 1;
    for (k = 0; k < MAX_DEV; k++)
        if (dev[k].used && dev[k].hc_i == i)
            return 1;
    return 0;
}

static void idle_look(struct hc *h, int i)
{
    int r;
    if (!h->ops->run || h->died)
        return;
    r = usb_idle_step(&h->stopped, &h->idle_since, hc_busy(h, i), timer_ticks());
    if (r == USB_IDLE_KEEP)
        return;
    h->ops->run(h, r == USB_IDLE_START);
    if (r == USB_IDLE_STOP)
        h->stops++;
    kprintf("GLOS-USB %s %02x:%02x.%u schedule=%s stops=%u\n", h->ops->name, h->pci->bus, h->pci->dev, h->pci->fn,
            r == USB_IDLE_START ? "running" : "stopped", h->stops);
}

static void usb_thread(void *arg)
{
    int i, p;
    u32 last_scan = timer_ticks() - 1024, last_hubs = timer_ticks();
    (void)arg;
    for (i = 0; i < nhc; i++)                   /* (each begins its second now: what connects is seen first) */
        hc[i].idle_since = timer_ticks();
    for (;;) {
        u32 gen = usb_gen();                    /* (before the pipes are looked at: an interrupt after it ends the
                                                   wait below at once) */
        for (i = 0; i < nhc; i++)
            pipes_poll(&hc[i]);
        usbline_service();                      /* (serial adapters: their settings, packets out, held pipes: U9) */
        usbnet_service();                       /* (network adapters: frames in and out, U10) */
        for (i = 0; i < MAX_DEV; i++)           /* (a resting pipe's time to be asked again: pipes_poll) */
            if (dev[i].used && dev[i].pipe && dev[i].resting && (s32)(timer_ticks() - dev[i].rearm_at) >= 0) {
                dev[i].resting = 0;
                pipe_arm(&hc[dev[i].hc_i], &dev[i]);
            }
        if (leds_due) {                         /* the LEDs a program set, to every USB keyboard */
            leds_due = 0;
            for (i = 0; i < MAX_DEV; i++)
                if (dev[i].used && dev[i].kind == USB_KIND_KBD)
                    kbd_leds(&hc[dev[i].hc_i], &dev[i], leds_want);
        }
        if (rep_code && (s32)(timer_ticks() - rep_next) >= 0) {     /* a USB keyboard's held key repeats */
            vkbc_key(rep_code, 1);
            rep_next += rep_every;
            if ((s32)(timer_ticks() - rep_next) > 0)
                rep_next = timer_ticks() + rep_every;
        }
        for (i = 0; i < MAX_DEV; i++)           /* a hub whose status pipe spoke (or, a second on, any hub) */
            if (dev[i].used && dev[i].nports && (dev[i].hub_dirty || timer_ticks() - last_hubs > 1024))
                hub_poll(&hc[dev[i].hc_i], i);
        if (timer_ticks() - last_hubs > 1024)
            last_hubs = timer_ticks();
        /* (the pipes every 2 ms; the root ports every 100. With no pipe open, no device to hear from, the next scan
           at once: the 2 ms round was 500 thread switches a second for nothing on a PC whose keyboard and mouse
           aren't USB's, 1.5% of a busy DOS program's time on bench A's Pentium II, P1, 2026-12-04. U8: a pipe on a
           controller whose interrupt is on wakes the thread when it has a report; only a polled one's pipes keep
           the 2 ms round. The hubs' second and a held key's repeat end the wait too.) */
        if (timer_ticks() - last_scan < 102) {
            int polled = 0, hubs = 0;
            u32 until = last_scan + 102, f;
            for (i = 0; i < MAX_DEV; i++) {
                if (dev[i].used && dev[i].pipe && !hc[dev[i].hc_i].irq_on)
                    polled = 1;
                else if (dev[i].used && dev[i].nports)
                    hubs = 1;
                if (dev[i].used && dev[i].pipe && dev[i].resting && (s32)(dev[i].rearm_at - until) < 0)
                    until = dev[i].rearm_at;    /* (a resting pipe's re-arm, whichever way the controller tells) */
            }
            if (polled)
                until = timer_ticks() + 2;
            if (hubs && (s32)(last_hubs + 1025 - until) < 0)
                until = last_hubs + 1025;
            if (rep_code && (s32)(rep_next - until) < 0)
                until = rep_next;
            f = irq_save();
            if (usb_gen() == gen)
                thread_wait(&usb_q, until ? until : 1);
            irq_restore(f);
            continue;
        }
        last_scan = timer_ticks();
        for (i = 0; i < nhc; i++)
            irq_check(&hc[i]);
        for (i = 0; i < nhc; i++)
            idle_look(&hc[i], i);
        for (i = 0; i < nhc; i++)
            for (p = 0; p < hc[i].ports && p < MAX_PORTS; p++) {
                if (hc[i].ops->port_changed(&hc[i], p)) {   /* a change: whatever was there is gone, attempts
                                                               start again */
                    detach(&hc[i], p);
                    hc[i].tries[p] = 0;
                }
                if (hc[i].ops->port_connected(&hc[i], p) && !hc[i].port_dev[p] && hc[i].tries[p] < 3) {
                    hc[i].tries[p]++;
                    wait_ms(100);               /* (USB 1.1 §7.1.7.3: 100 ms for the power to settle) */
                    attach(&hc[i], p);
                }
            }
    }
}

/* ---- the controllers */

static void uhci_leave(struct hc *h)
{
    stop(h);
    reset(h);
    outw((u16)(h->io + USBINTR), 0);
    if (h->legsup != 0xFFFF)
        pci_write32(h->pci->bus, h->pci->dev, h->pci->fn, UHCI_LEGSUP, h->legsup | LEGSUP_CLEAR);
}

static u32 uhci_stat(struct hc *h, char *b, u32 room)
{
    u32 n = (u32)ksnprintf(b, room, "uhci %02x:%02x.%u io=%x ports=%u frame=%u\n", h->pci->bus, h->pci->dev,
                           h->pci->fn, h->io, h->ports, inw((u16)(h->io + FRNUM)) & 0x7FF);
    if (relinks && n && n < room)               /* (the bulk QH's stale elements put right: all UHCIs', if any) */
        n += (u32)ksnprintf(b + n - 1, room - n + 1, " relinks=%u\n", relinks) - 1;
    return n;
}

static u32 uhci_detail(struct hc *h, char *b, u32 room)
{
    return (u32)ksnprintf(b, room, "%u ports, its registers at %x\n", h->ports, h->io);
}

/* (U8) USBSTS's causes (set whether or not they interrupt: only an interrupt's are asked for), cleared by 1s. */
static u32 uhci_intr(struct hc *h, int ack)
{
    u16 st = inw((u16)(h->io + USBSTS)) & STS_INTR;
    if (st & 0x18)                              /* (host system error, process error: it halts) */
        h->died = 1;
    if (st && ack)
        outw((u16)(h->io + USBSTS), st);
    return st;
}

/* (U8) IOC, short packet and timeout/CRC (errors interrupt as they are), and the legacy register's routing of the
   interrupt to the PCI line, which take() left off (the BIOS's SMI off with it). */
static void uhci_intr_on(struct hc *h, int on)
{
    outw((u16)(h->io + USBINTR), on ? INTR_ON : 0);
    if (h->legsup != 0xFFFF)
        pci_write32(h->pci->bus, h->pci->dev, h->pci->fn, UHCI_LEGSUP, LEGSUP_CLEAR | (on ? LEGSUP_PIRQ : 0));
}

/* (2026-12-31, usbidle.h) Run/Stop: stopped, the controller halts at the end of its frame and reads no more of its
   frame list (HCHalted); its root ports keep their status (PORTSC) all the while. Started, from the frame it
   stopped at, the frame list where it was: as take() left it. */
static void uhci_run(struct hc *h, int on)
{
    int i;
    if (!on) {
        stop(h);
        return;
    }
    outw((u16)(h->io + USBCMD), CMD_RS | CMD_CF | CMD_MAXP);
    for (i = 0; i < 20 && (inw((u16)(h->io + USBSTS)) & STS_HCH); i++)
        wait_ms(1);
}

static const struct hcd_ops uhci_ops = {
    "uhci", uhci_control, uhci_intr_arm, uhci_intr_done, uhci_intr_off, uhci_intr_out, uhci_bulk_ready, uhci_bulk,
    uhci_port_changed, uhci_port_connected, uhci_port_reset, uhci_leave, uhci_stat, uhci_detail, 0, 0, 0,
    uhci_intr, uhci_intr_on, uhci_out_start, uhci_out_done, uhci_out_off, uhci_in_start, uhci_in_done,
    uhci_stream_start, uhci_stream_done, uhci_stream_off, uhci_stream_send, uhci_run,
};

static int take(struct pci_dev *pd)
{
    struct hc *h = &hc[nhc];
    u32 cmd;
    int p;
    memset(h, 0, sizeof *h);
    h->ops = &uhci_ops;
    h->pci = pd;
    h->io = (pd->bar[4] & 1) ? (u16)(pd->bar[4] & 0xFFE0u) : 0;
    if (!h->io)
        return -1;
    /* (the legacy support register is the UHCI design guide's, every maker's: VIA's on the owner's PCChips M925G
       stayed with the BIOS's SMI while GLOS drove the controller until 2026-11-23, and its devices' set-up failed) */
    h->legsup = pci_read32(pd->bus, pd->dev, pd->fn, UHCI_LEGSUP) & 0xFFFF;
    if (!(h->frames = dma_alloc(1, &h->frames_phys)) || !(h->pool = dma_alloc(1, &h->pool_phys)))
        return -2;
    h->qh_ctrl = (struct uhci_qh *)h->pool;     /* the page: the control QH at 0, the pipes' QHs at 16-143, the
                                                   skeleton's at 144-239, the */
    h->qh_int = (struct uhci_qh *)(h->pool + 16);      /* control TDs at 256, the setup packet at 1536, the */
    h->td = (struct uhci_td *)(h->pool + 256);         /* pipes' TDs at 1600, their buffers at 2048, a control */
    h->setup = h->pool + 1536;                         /* transfer's data at 3072 */
    h->td_int = (struct uhci_td *)(h->pool + 1600);
    h->int_buf = h->pool + 2048;
    h->data = h->pool + 3072;
    h->qh_ctrl->head = UHCI_LP_T;
    h->qh_ctrl->elem = UHCI_LP_T;
    h->qh_skel = (struct uhci_qh *)(h->pool + 144);
    for (p = 0; p < SKEL; p++) {                /* the skeleton: each period's QH to the next shorter's, then control */
        h->qh_skel[p].head = (p ? PHYS(h, &h->qh_skel[p - 1]) : PHYS(h, h->qh_ctrl)) | UHCI_LP_Q;
        h->qh_skel[p].elem = UHCI_LP_T;
    }
    for (p = 0; p < NPIPE; p++) {               /* the pipes' QHs: linked when armed (pipe_link) */
        h->qh_int[p].head = UHCI_LP_T;
        h->qh_int[p].elem = UHCI_LP_T;
        h->pipe_lvl[p] = 0xFF;
    }
    for (p = 0; p < 1024; p++) {                /* frame p: the skeleton at the largest period that divides p */
        u32 j = 0;
        while (j + 1 < SKEL && !(p & (1 << j)))
            j++;
        h->frames[p] = PHYS(h, &h->qh_skel[j]) | UHCI_LP_Q;
    }
    if (h->legsup != 0xFFFF)                    /* no SMI, no PCI interrupt, its status cleared */
        pci_write32(pd->bus, pd->dev, pd->fn, UHCI_LEGSUP, LEGSUP_CLEAR);
    cmd = pci_read32(pd->bus, pd->dev, pd->fn, 0x04);
    pci_write32(pd->bus, pd->dev, pd->fn, 0x04, (cmd & 0xFFFF) | 0x0005);       /* I/O space, bus master */
    stop(h);
    outw((u16)(h->io + USBINTR), 0);
    outw((u16)(h->io + USBCMD), CMD_GRESET);    /* the bus reset too: 10 ms (the design guide's) */
    wait_ms(11);
    outw((u16)(h->io + USBCMD), 0);
    wait_ms(1);
    reset(h);
    outw((u16)(h->io + USBINTR), 0);
    outw((u16)(h->io + USBSTS), 0x3F);
    outw((u16)(h->io + FRNUM), 0);
    outl((u16)(h->io + FRBASE), h->frames_phys);
    outb((u16)(h->io + SOFMOD), 0x40);
    outw((u16)(h->io + USBCMD), CMD_RS | CMD_CF | CMD_MAXP);
    for (p = 0; p < 2; p++)                     /* root ports: bit 7 reads 1 (the design guide's way to count) */
        if (port_read(h, p) & 0x0080)
            h->ports = (u8)(p + 1);
    pd->keeper = DEV_GLOS;
    pci_claim(pd);
    vdev_hide(h->io, 32);
    kprintf("GLOS-USB uhci %02x:%02x.%u io=%x ports=%u legsup=%04x%s\n", pd->bus, pd->dev, pd->fn, h->io, h->ports,
            h->legsup, h->slow_reset ? " reset=slow" : "");
    nhc++;
    return 0;
}

void usb_late(void)
{
    char v[8];
    int i;
    struct pci_dev *pd;
    if (started)
        return;
    started = 1;
    v[0] = 0;
    kcfg_get("usb", "enabled", v, sizeof v);
    if (!strcmp(v, "off")) {
        kprintf("GLOS-USB off\n");
        return;
    }
    if (vdos_usb_bios()) {                      /* (a native start from a USB stick, by the BIOS's calls: taking
                                                   its controller would end them; kernel/vm/vdos.c) */
        left = 1;
        kprintf("GLOS-USB left to the BIOS: drive C: is its disk\n");
        return;
    }
    ehci_take_all();                            /* (phase H: USB 2.0's ports to their UHCI companions first) */
    for (i = 0; (pd = pci_at(i)) != 0 && nhc < MAX_HC; i++)
        if (pd->class == 0x0C && pd->subclass == 0x03 && pd->progif == 0x00 && !dev_pci_off(pd, "uhci")) {
            char w[8];
            int e = take(pd);
            dev_note(pci_where(pd, w), "uhci", e ? DEVS_REFUSED : DEVS_ON, e ? (e == -2 ? "no-memory" : "no-io") : "", 0);
        }
    for (i = 0; (pd = pci_at(i)) != 0 && nhc < MAX_HC; i++)     /* (U3) OHCI's: ALi, SiS, NEC, OPTi */
        if (pd->class == 0x0C && pd->subclass == 0x03 && pd->progif == 0x10 && !dev_pci_off(pd, "ohci")) {
            char w[8];
            int e = ohci_take(&hc[nhc], pd);
            if (!e)
                nhc++;
            dev_note(pci_where(pd, w), "ohci", e ? DEVS_REFUSED : DEVS_ON, e ? (e == -2 ? "no-memory" : "no-registers") : "",
                     0);
        }
    for (i = 0; i < MAX_HC && nhc < MAX_HC; i++)              /* (U4) EHCI's, after their companions: [usb] ehci on */
        if (ehci_drive(&hc[nhc], i) == 0)
            nhc++;
    irq_start();
    if (nhc)
        thread_create("usb", PRIO_NORMAL, usb_thread, 0);
}

void usb_leave(void)
{
    int i;
    leaving = 1;                                /* (86Box's HCRESET never clears: reset() waits its 10 ms) */
    for (i = 0; i < nhc; i++) {
        if (hc[i].irq_on)                       /* (U8: as the BIOS had them, no interrupt of ours) */
            hc[i].ops->intr_on(&hc[i], 0);
        hc[i].irq_on = 0;
        hc[i].ops->leave(&hc[i]);
    }
    ehci_leave();                               /* (the ports back to EHCI, as the BIOS had them) */
}

int usb_off(void) { char v[8]; v[0] = 0; kcfg_get("usb", "enabled", v, sizeof v); return !strcmp(v, "off"); }

int usb_left(void) { return left; }

/* The Devices list's (devlist.c): a controller's details, if it is GLOS's ... */
u32 usb_hc_detail(const struct pci_dev *pd, char *b, u32 room)
{
    int i;
    for (i = 0; i < nhc; i++)
        if (hc[i].pci == pd)
            return hc[i].ops->detail(&hc[i], b, room);
    return 0;
}

/* ... and every device plugged into GLOS's controllers, a line each (devlist.h's form), under its controller.
   A device GLOS has no driver for is there, and says so (state=none). */
/* (U7, API 2.35) A device's id as glos devices and SYS STAT's DEVICE_LIST and DRIVES name it ("usb1:2"): the one
   place it is made. */
static u32 usb_dev_id(const struct usb_dev *d, char *out, u32 room)
{
    char w[16];
    return (u32)ksnprintf(out, room, "usb%u:%s", d->hc_i, loc(d, w));
}

/* (DEVICE_LIST's game port source) The device feeding joystick pad n (0, 1): its id, or "" if none does. */
u32 usb_pad_id(int n, char *out, u32 room)
{
    int i;
    if (room)
        out[0] = 0;
    for (i = 0; i < MAX_DEV; i++)
        if (dev[i].used && dev[i].pad == n + 1)
            return usb_dev_id(&dev[i], out, room);
    return 0;
}

u32 usb_dev_lines(char *b, u32 room)
{
    u32 n = 0;
    int i;
    for (i = 0; i < MAX_DEV && n + 200 < room; i++)
        if (dev[i].used) {
            char p[8];
            const char *is = dev[i].is ? dev[i].is : "other";
            n += usb_dev_id(&dev[i], b + n, room - n);
            n += (u32)ksnprintf(b + n, room - n, " kind=usbdev state=%s driver=%s parent=%s vendor=%04x device=%04x "
                                "class=%02x%02x%02x speed=%s\n  %u reports, %u errors\n",
                                !strcmp(is, "other") ? "none" : "on", is, pci_where(hc[dev[i].hc_i].pci, p),
                                dev[i].vendor, dev[i].product, dev[i].dclass ? dev[i].dclass : dev[i].iclass,
                                dev[i].dclass ? dev[i].dsub : dev[i].isub, dev[i].dclass ? dev[i].dproto : dev[i].iproto,
                                dev[i].low ? "low" : hc[dev[i].hc_i].ops->high ? "high" : "full", dev[i].reports, dev[i].errors);
            if (dev[i].store && n + 120 < room) {       /* (a disk: what it says it is, and its size) */
                const struct msc *m = &stores[dev[i].store - 1].m;
                n += (u32)ksnprintf(b + n, room - n, "  disk %s %s, %u blocks of %u (%u MB), %u commands, %u resets%s%s\n",
                                    m->vendor, m->product, m->blocks, m->block_size, m->blocks / 2048, m->commands,
                                    m->resets, stores[dev[i].store - 1].letters ? ", drives " : "",
                                    stores[dev[i].store - 1].letters ? stores[dev[i].store - 1].where : "");
            }
            if (dev[i].line && n + 80 < room) {        /* (a serial adapter: its line and COM number, U9) */
                u32 com = line_com_of(dev[i].line);
                n += (u32)(com ? ksnprintf(b + n, room - n, "  serial line USB%u, the PC's COM%u\n", dev[i].line, com)
                               : ksnprintf(b + n, room - n, "  serial line USB%u, no COM number\n", dev[i].line));
            }
        }
    return n;
}

/* (2.36, SYS STAT's USB_LIST) The controllers GLOS drives, then every device plugged in, as records (at most max):
   how many there are in all. The same words as usb_dev_lines' (DEVICE_LIST's ids, glos usb's driver=). */
static unsigned hc_kind(const struct hc *h)
{
    const char *n = h->ops && h->ops->name ? h->ops->name : "";
    return !strcmp(n, "ehci") ? GLOS_USBHC_EHCI : !strcmp(n, "ohci") ? GLOS_USBHC_OHCI : GLOS_USBHC_UHCI;
}

_Static_assert(MAX_HC + MAX_DEV <= 24, "USB_LIST's room in api2sys.c (USB_ROOM) holds 24 records");

u32 usb_records(struct glos_sys_usb *r, u32 max)
{
    u32 n = 0;
    int i;
    char p[8];

    for (i = 0; i < nhc; i++, n++) {
        struct glos_sys_usb *u = &r[n];
        if (n >= max)
            continue;
        memset(u, 0, sizeof *u);
        u->size = sizeof *u;
        u->kind = GLOS_USBR_CONTROLLER;
        ksnprintf(u->id, sizeof u->id, "%s", pci_where(hc[i].pci, p));
        u->hc = hc_kind(&hc[i]);
        u->ports = hc[i].ports;
        u->speed = hc[i].ops->high ? GLOS_USBSPEED_HIGH : GLOS_USBSPEED_FULL;
        u->vendor = hc[i].pci->vendor, u->product = hc[i].pci->device;
        ksnprintf(u->is, sizeof u->is, "%s", hc[i].ops->name);
        u->state = GLOS_DEVS_OK;
    }
    for (i = 0; i < MAX_DEV; i++) {
        const struct usb_dev *d = &dev[i];
        struct glos_sys_usb *u = &r[n];
        const char *is = d->is ? d->is : "other";
        if (!d->used)
            continue;
        if (n++ >= max)
            continue;
        memset(u, 0, sizeof *u);
        u->size = sizeof *u;
        u->kind = GLOS_USBR_DEVICE;
        usb_dev_id(d, u->id, sizeof u->id);
        if (d->parent && d->parent <= MAX_DEV)
            usb_dev_id(&dev[d->parent - 1], u->parent, sizeof u->parent);
        else
            ksnprintf(u->parent, sizeof u->parent, "%s", pci_where(hc[d->hc_i].pci, p));
        u->hc = hc_kind(&hc[d->hc_i]);
        u->port = d->parent ? d->hport : d->port;
        u->ports = !strcmp(is, "hub") ? d->nports : 0;
        u->speed = d->low ? GLOS_USBSPEED_LOW : hc[d->hc_i].ops->high ? GLOS_USBSPEED_HIGH : GLOS_USBSPEED_FULL;
        u->vendor = d->vendor, u->product = d->product, u->release = d->release;
        u->dclass = d->dclass, u->dsub = d->dsub, u->dproto = d->dproto;
        u->iclass = d->iclass, u->isub = d->isub, u->iproto = d->iproto;
        ksnprintf(u->is, sizeof u->is, "%s", is);
        ksnprintf(u->maker, sizeof u->maker, "%s", d->maker);
        ksnprintf(u->name, sizeof u->name, "%s", d->name);
        u->state = !strcmp(is, "other") ? GLOS_DEVS_NO_DRIVER : GLOS_DEVS_OK;
        u->reports = d->reports, u->errors = d->errors;
        if (d->store && stores[d->store - 1].letters && stores[d->store - 1].where[0])
            ksnprintf(u->drive, sizeof u->drive, "%.2s", stores[d->store - 1].where);
        if (d->line)
            u->com = line_com_of(d->line);
    }
    return n;
}

int usb_stat(char *b, u32 room)
{
    u32 n = 0;
    int i;
    if (!started || !nhc)
        return ksnprintf(b, room, "usb %s\n", !started ? "not-started" : "none");
    for (i = 0; i < nhc && n < room; i++) {
        n += hc[i].ops->stat(&hc[i], b + n, room - n);
        if (n && n < room && b[n - 1] == '\n')    /* (U8) its interrupt: its line and how many, or polled */
            n += (u32)(hc[i].irq_on ? ksnprintf(b + n - 1, room - n + 1, " irq=%u irqs=%u\n", hc[i].pci->irq, hc[i].irqs)
                                    : ksnprintf(b + n - 1, room - n + 1, " irq=polled\n")) - 1;
        if (n && n < room && b[n - 1] == '\n' && hc[i].ops->run)     /* (usbidle.h: its schedule, and its stops) */
            n += (u32)ksnprintf(b + n - 1, room - n + 1, " schedule=%s stops=%u\n",
                                hc[i].stopped ? "stopped" : "running", hc[i].stops) - 1;
    }
    for (i = 0; i < MAX_DEV && n < room; i++)
        if (dev[i].used) {
            char w[16];
            n += (u32)ksnprintf(b + n, room - n, "port=%s addr=%u speed=%s id=%04x:%04x is=%s%s reports=%u errors=%u",
                                loc(&dev[i], w), dev[i].addr, dev[i].low ? "low" : hc[dev[i].hc_i].ops->high ? "high" : "full", dev[i].vendor,
                                dev[i].product, dev[i].is, dev[i].pad ? (dev[i].pad == 1 ? " pad=1" : " pad=2") : "",
                                dev[i].reports, dev[i].errors);
            if (dev[i].store && stores[dev[i].store - 1].used) {    /* (U6: a stick's commands, by kind) */
                const struct msc *m = &stores[dev[i].store - 1].m;
                n += (u32)ksnprintf(b + n, room - n, " reads=%u/%u writes=%u/%u", m->rd_cmds, m->rd_blocks, m->wr_cmds,
                                    m->wr_blocks);
            }
            n += (u32)ksnprintf(b + n, room - n, "\n");
        }
    if (n < room)
        n += usb_line_stat(b + n, room - n);    /* (serial adapters' lines: U9) */
    if (n < room)
        n += usbnet_stat(b + n, room - n);      /* (a network adapter's card: U10) */
    if (n < room)
        n += line_stat(b + n, room - n);        /* (what each COM number is: line.h) */
    return (int)n;
}
