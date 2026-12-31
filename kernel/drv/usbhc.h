/* GLOS's USB stack's host controllers, for the files that drive one kind each (kernel/drv/uhci.c, which also has
 * everything above the controllers: enumeration, hubs, HID, pads, disks; kernel/drv/ohci.c). Internal: not a
 * kernel-wide header. */
#ifndef K_USBHC_H
#define K_USBHC_H
#include "pci.h"
#include "sched.h"
#include "usb.h"

#define MAX_HC          8               /* (an ICH9's six UHCIs and two EHCIs; an ICH5's four and one) */
#define MAX_DEV         16
#define MAX_PORTS       16              /* a root hub's ports (UHCI has 2; OHCI up to 15) */
#define NTD             40
#define NPIPE           8               /* interrupt IN pipes, a controller */

/* (U3, 2026-11-26) What each kind of host controller does for the rest (enumeration, hubs, HID, pads, disks: all
   of this file but the UHCI part): UHCI's below, OHCI's in ohci.c. Control transfers come one at a time (the
   caller holds the lock); a pipe's report, bulk pieces from and into h->bulk_buf, the root ports. */
struct hc;
struct hcd_ops {
    const char *name;
    int (*control)(struct hc *h, u32 addr, u32 maxp, int low, const u8 setup[8], void *data, u32 *got, u32 *status);
    void (*intr_arm)(struct hc *h, struct usb_dev *d);         /* the pipe's next report asked for */
    int (*intr_done)(struct hc *h, struct usb_dev *d, const u8 **r, u32 *len, u32 *status);  /* 0 not yet, 1 a
                                                   report (r, len; the toggle the controller's or flipped here),
                                                   -1 an error (status) */
    void (*intr_off)(struct hc *h, struct usb_dev *d);
    int (*intr_out)(struct hc *h, struct usb_dev *d, const u8 *data, u32 len, u32 *status);  /* 0, or -1 */
    int (*bulk_ready)(struct hc *h);                            /* h->bulk_buf made: 0, or -1 */
    int (*bulk)(struct hc *h, struct usb_dev *d, int in, u32 n, u32 *got);     /* as msc_ops' bulk, n <= BULK_BUF */
    int (*port_changed)(struct hc *h, int p);                  /* 1: its connection changed (the change cleared) */
    int (*port_connected)(struct hc *h, int p);
    int (*port_reset)(struct hc *h, int p, int *low);          /* reset and enabled: 0 (low: its speed), or -1 */
    void (*leave)(struct hc *h);                                /* glos exit: as the BIOS had it */
    u32 (*stat)(struct hc *h, char *b, u32 room);              /* glos usb's line for it */
    u32 (*detail)(struct hc *h, char *b, u32 room);            /* the Devices list's */
    /* (U4, EHCI's alone: NULL and 0 for the others) Whether it keeps a device its port's reset found (its
       configuration read, not yet set): 0 gives it away, the port back to its companion controller, where the
       device is found again at full speed. And its speed's name in the log. */
    int (*keeps)(struct hc *h, const struct usb_dev *d);
    void (*give_away)(struct hc *h, int p);
    int high;
    /* (U8, interrupt-driven USB) Its interrupt's causes that are enabled and set (UHCI's and EHCI's USBSTS, OHCI's
       HcInterruptStatus), cleared if ack: 0, not its interrupt. And its completion interrupts on or off. */
    u32 (*intr)(struct hc *h, int ack);
    void (*intr_on)(struct hc *h, int on);
    /* (U9, a serial adapter's bulk OUT: UHCI's and OHCI's; 0 for EHCI, which keeps no full-speed device) One packet
       of len bytes (64 at most) out on d->ep_out from pipe slot k (the device's second, d->pipe2 - 1), started and
       not waited for: out_done says 0 not yet, 1 sent (the toggle flipped), -1 an error (status); out_off: the
       slot's endpoint off the schedule (the device gone). */
    void (*out_start)(struct hc *h, struct usb_dev *d, u32 k, const u8 *data, u32 len);
    int (*out_done)(struct hc *h, struct usb_dev *d, u32 k, u32 *status);
    void (*out_off)(struct hc *h, u32 k);
    /* (U9, a serial adapter's interrupt IN beside its bulk pipes: the PL2303's line state) One packet in on d->ep_iin
       from pipe slot k (its third, d->pipe3 - 1), started and not waited for (asked every frame until it comes):
       in_done says 0 not yet, 1 come (r, len; the toggle flipped), -1 an error (status). Off: out_off(k). */
    void (*in_start)(struct hc *h, struct usb_dev *d, u32 k);
    int (*in_done)(struct hc *h, struct usb_dev *d, u32 k, const u8 **r, u32 *len, u32 *status);
    /* (U10, a network adapter's frames) Two streams a controller, on the schedule's bulk part after the storage's
       queue: 0 receives (on d->ep_bin), 1 sends (d->ep_bout). stream_start: a receive of len bytes at most
       (STREAM_BUF; EHCI's ERX_BUF) started and not waited for, ended by a short packet (which must be 0; data
       unused). stream_send (U10.5): n frames (STREAM_SENDS at most, STREAM_FRAME bytes each at most) copied in, each
       its own transfer (one of a whole number of packets ended by a zero-length one), chained on the send's queue so
       that the controller goes from one to the next by itself: how many it took (from the first: as many as its TDs
       hold), or -1. stream_done: 0 not yet, 1 done (a receive's bytes copied to out, room at most; *got: a send's,
       all its frames' bytes), -1 an error (a send's frames lost from the first that failed). The toggles are the
       device's (tog_bin, tog_bout). stream_off: both off the schedule (the device gone). */
    int (*stream_start)(struct hc *h, struct usb_dev *d, int which, const u8 *data, u32 len);
    int (*stream_done)(struct hc *h, struct usb_dev *d, int which, u8 *out, u32 room, u32 *got);
    void (*stream_off)(struct hc *h);
    int (*stream_send)(struct hc *h, struct usb_dev *d, const u8 *const *frame, const u16 *len, u32 n);
    /* (2026-12-31, for C3: usbidle.h) Its schedule stopped (0: no memory read or written frame by frame, its root
       ports' registers still kept) or started again (1), as uhci.c's idle_look says: nothing on its ports a second,
       or something there now. */
    void (*run)(struct hc *h, int on);
};
#define STREAM_BUF 2048                 /* (a frame of 1514 bytes, and room) */
#define STREAM_SENDS 8                  /* (U10.5) frames a send at most: lwIP's TCP_SND_BUF is 8 segments */
#define STREAM_FRAME 1536               /* ... each this at most (usbnet.c's FRAME), at this stride in the buffer */
/* (U9) uhci.c's, for kernel/drv/usbline.c: a device by its index in dev[], each from the USB thread but the poke. */
int usb_dev_control(int i, const u8 setup[8], u8 *data);   /* a request, its data stage's bytes (setup's wLength)
                                                           in data, out or in: 0, or -1 */
int usb_dev_out_start(int i, const u8 *data, u32 len);  /* a packet out from its second pipe slot: the bytes
                                                           taken (its OUT's packet size at most), or -1 */
int usb_dev_out_done(int i, u32 *status);               /* 0 not yet, 1 sent, -1 an error (none started: -1) */
void usb_dev_rearm(int i);                              /* its IN pipe, held for want of room, asked again */
int usb_dev_stream_start(int i, int which, const u8 *data, u32 len);    /* (U10) as hcd_ops' stream_start: 0, -1 */
int usb_dev_stream_done(int i, int which, u8 *out, u32 room, u32 *got); /* ... stream_done's; -1 too with none */
int usb_dev_stream_send(int i, const u8 *const *frame, const u16 *len, u32 n);   /* (U10.5) ... stream_send's */
int usb_dev_in_start(int i);                            /* its third slot's interrupt IN asked: 0, -1 none */
int usb_dev_in_done(int i, const u8 **r, u32 *len);     /* 0 not yet, 1 come (r, len), -1 an error (none: -1) */
void usb_poke_thread(void);                             /* the USB thread looks again (any thread, interrupts off too) */
int ehci_drive(struct hc *h, int i);    /* (ehci.c) the i-th EHCI handed over, driven: 0, -1 not ([usb] ehci off,
                                           none, no memory) */

struct hc {
    const struct hcd_ops *ops;
    void *priv;                         /* another kind's own (OHCI's: ohci.c) */
    struct pci_dev *pci;
    u16 io;
    u32 legsup;                         /* as found, for usb_leave */
    u32 *frames;                        /* the frame list (1024 links) */
    u32 frames_phys;
    u8 *pool;                           /* a page: the control QH, the TDs, the setup packet and a data buffer */
    u32 pool_phys;
    struct uhci_qh *qh_ctrl, *qh_int;   /* the control QH; the pipes' QHs (NPIPE), each behind its period's skeleton */
    struct uhci_qh *qh_skel;            /* (UHCI) the skeleton: a QH for each period of 1, 2, 4 ... 32 frames */
    u8 pipe_lvl[NPIPE];                 /* ... the period a pipe's QH is linked at (2^lvl frames), 0xFF: not linked */
    struct uhci_td *td, *td_int;        /* a control transfer's TDs; a TD a pipe */
    u8 *setup, *data, *int_buf;         /* the setup packet, a control transfer's data, 64 bytes a pipe */
    u8 ports, slow_reset;
    u8 port_dev[MAX_PORTS];             /* the device on each root port: its index + 1, 0 none */
    u8 tries[MAX_PORTS];                /* attempts at the device there since it connected (3 at most) */
    /* (U1) control transfers from more than one thread (the usb thread's, a disk's reader's): one at a time */
    volatile u8 ctrl_busy, bulk_busy;
    struct waitq ctrl_q, bulk_q;
    /* bulk transfers (a mass-storage device's), a block of their own: the QH after the control one, BULK_TDS TDs
       and a BULK_BUF buffer; one transfer at a time (bulk_busy) */
    u8 *bulk;
    u32 bulk_phys;
    struct uhci_qh *qh_bulk;
    struct uhci_td *td_bulk;
    u8 *bulk_buf;
    /* (U8) its completion interrupt on its PCI line (usb_irq), or polled (irq_on 0: no line, [usb] irq off, or
       its interrupt never came: irq_check); interrupts taken; looks at its causes left set with none taken since
       the look before (irq_check), and the count at that look */
    u8 irq_on, irq_stale;
    u32 irqs, irqs_looked;
    u8 died, died_said;                 /* a cause that stops it (OHCI's unrecoverable error, UHCI's and EHCI's host
                                           system or process error), seen by intr: said once (irq_check) */
    /* (U10) its streams' block (UHCI's: two QHs, their TDs, their buffers), made at the first stream_start */
    u8 *stream;
    u32 stream_phys;
    u32 stream_n[2];                    /* each stream's TDs in its transfer now (0: none) */
    u32 stream_len[2];                  /* ... and its bytes (a send's: all its frames') */
    u8 stream_tog;                      /* (EHCI's send) the OUT toggle after its last packet */
    /* (2026-12-31, usbidle.h) its schedule stopped for want of anything on its ports; the tick it last had
       something (or began); how many times it has stopped */
    u8 stopped;
    u32 idle_since, stops;
};
#define BULK_TDS 256
#define BULK_BUF 16384                  /* (256 packets of 64) */
#define BPHYS(h, p) ((h)->bulk_phys + (u32)((const u8 *)(p) - (h)->bulk))

void usb_wait_ms(u32 ms);               /* (uhci.c's wait: a sleep, or at glos exit a busy wait) */
void usb_nap(void);                     /* a tick's wait in a transfer (on the VM's thread: vdos_disk_breathe) */
u32 usb_gen(void);                      /* (U8) the controllers' interrupts so far: taken before looking at a transfer */
void usb_doze(struct hc *h, u32 gen);   /* ... and its wait: until h's interrupt (none since gen), a few ticks at
                                           most (the causes that don't interrupt); polled: usb_nap */
int ohci_take(struct hc *h, struct pci_dev *pd);        /* (ohci.c) 0, -1 no registers, -2 no memory */

#endif
