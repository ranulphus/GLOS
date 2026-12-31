/* uhci_control_tds (kernel/drv/uhcitd.c, docs/gamepad.md J2): the TDs of a control transfer, as Intel's UHCI design
 * guide lays them out and the USB 1.1 specification orders them. And (2026-12-31) usb_idle_step (usbidle.h): when a
 * controller's schedule stops, nothing on its ports for a second, and starts again (every kind's: uhci.c's idle_look). */
#include <stdio.h>
#include <string.h>
#include "usb.h"
#include "usbidle.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static u32 pid(const struct uhci_td *t) { return t->token & 0xFF; }
static u32 addr(const struct uhci_td *t) { return t->token >> 8 & 0x7F; }
static u32 toggle(const struct uhci_td *t) { return t->token >> 19 & 1; }
static u32 maxlen(const struct uhci_td *t) { return ((t->token >> 21) + 1) & 0x7FF; }

int main(void)
{
    struct uhci_td td[16];
    const u8 get_dev[8] = { 0x80, 6, 0, 1, 0, 0, 18, 0 }, set_addr[8] = { 0x00, 5, 3, 0, 0, 0, 0, 0 };
    const u8 get_cfg[8] = { 0x80, 6, 0, 2, 0, 0, 64, 0 };
    u32 n, i;

    /* GET_DESCRIPTOR(device, 18) to address 0 with 8-byte packets, full speed: SETUP, IN x3 (8, 8, 2), status OUT */
    memset(td, 0, sizeof td);
    n = uhci_control_tds(td, 16, 0x1000, get_dev, 0x2000, 0x3000, 0, 8, 0);
    CHECK(n == 5);
    CHECK(pid(&td[0]) == USB_PID_SETUP && toggle(&td[0]) == 0 && maxlen(&td[0]) == 8 && td[0].buf == 0x2000);
    CHECK(pid(&td[1]) == USB_PID_IN && toggle(&td[1]) == 1 && maxlen(&td[1]) == 8 && td[1].buf == 0x3000);
    CHECK(pid(&td[2]) == USB_PID_IN && toggle(&td[2]) == 0 && maxlen(&td[2]) == 8 && td[2].buf == 0x3008);
    CHECK(pid(&td[3]) == USB_PID_IN && toggle(&td[3]) == 1 && maxlen(&td[3]) == 2 && td[3].buf == 0x3010);
    CHECK(pid(&td[4]) == USB_PID_OUT && toggle(&td[4]) == 1 && maxlen(&td[4]) == 0 && (td[4].ctrl & UHCI_TD_IOC));
    for (i = 0; i < n; i++) {
        CHECK(td[i].ctrl & UHCI_TD_ACTIVE);
        CHECK(!(td[i].ctrl & UHCI_TD_LS));
        CHECK(addr(&td[i]) == 0);
        CHECK(i + 1 < n ? td[i].link == ((0x1000 + (i + 1) * 32) | UHCI_LP_VF) : td[i].link == UHCI_LP_T);
    }
    CHECK((td[1].ctrl & UHCI_TD_SPD) && !(td[0].ctrl & UHCI_TD_SPD) && !(td[4].ctrl & UHCI_TD_SPD));
    CHECK(((td[0].token >> 21) & 0x7FF) == 7 && ((td[4].token >> 21) & 0x7FF) == 0x7FF);   /* (n - 1; none 7FFh) */

    /* SET_ADDRESS(3): no data stage, so the status stage is IN */
    memset(td, 0, sizeof td);
    n = uhci_control_tds(td, 16, 0x1000, set_addr, 0x2000, 0x3000, 0, 8, 1);
    CHECK(n == 2);
    CHECK(pid(&td[0]) == USB_PID_SETUP && pid(&td[1]) == USB_PID_IN && toggle(&td[1]) == 1 && maxlen(&td[1]) == 0);
    CHECK((td[0].ctrl & UHCI_TD_LS) && (td[1].ctrl & UHCI_TD_LS));

    /* GET_DESCRIPTOR(configuration, 64) from address 5 with 64-byte packets: one IN; and too few TDs: refused */
    memset(td, 0, sizeof td);
    n = uhci_control_tds(td, 16, 0x1000, get_cfg, 0x2000, 0x3000, 5, 64, 0);
    CHECK(n == 3 && addr(&td[1]) == 5 && maxlen(&td[1]) == 64 && pid(&td[2]) == USB_PID_OUT);
    CHECK(uhci_control_tds(td, 4, 0x1000, get_dev, 0x2000, 0x3000, 0, 8, 0) == 0);

    /* (U1) a bulk IN of 150 bytes on endpoint 2 with 64-byte packets from DATA1: 64, 64, 22, toggles 1 0 1, short
       packet detect on each, IOC on the last; the toggle left at 0. A bulk OUT of 64 from DATA0: one packet. */
    {
        u32 tg = 1;
        memset(td, 0, sizeof td);
        n = uhci_bulk_tds(td, 16, 0x4000, 1, 0x5000, 150, 9, 2, 64, &tg);
        CHECK(n == 3 && tg == 0);
        CHECK(pid(&td[0]) == USB_PID_IN && addr(&td[0]) == 9 && (td[0].token >> 15 & 0xF) == 2);
        CHECK(toggle(&td[0]) == 1 && toggle(&td[1]) == 0 && toggle(&td[2]) == 1);
        CHECK(maxlen(&td[0]) == 64 && maxlen(&td[2]) == 22 && td[2].buf == 0x5080);
        CHECK((td[0].ctrl & UHCI_TD_SPD) && (td[2].ctrl & UHCI_TD_IOC) && !(td[0].ctrl & UHCI_TD_IOC));
        CHECK(td[0].link == (0x4020 | UHCI_LP_VF) && td[2].link == UHCI_LP_T);
        tg = 0;
        n = uhci_bulk_tds(td, 16, 0x4000, 0, 0x5000, 64, 9, 1, 64, &tg);
        CHECK(n == 1 && tg == 1 && pid(&td[0]) == USB_PID_OUT && !(td[0].ctrl & UHCI_TD_SPD));
        tg = 0;
        CHECK(uhci_bulk_tds(td, 2, 0x4000, 1, 0x5000, 200, 9, 2, 64, &tg) == 0 && tg == 0);    /* (too many) */
    }
    {   /* (U10.5) a send of three frames, packets of 64 from DATA1: 100 (64, 36), 128 (64, 64, and a zero-length
           one), 30; depth first, IOC on the last alone */
        struct uhci_td s[8];
        const u32 at[3] = { 0x10000, 0x10600, 0x10C00 };
        const u16 len[3] = { 100, 128, 30 };
        u32 tg = 1, tds = 0;
        memset(s, 0, sizeof s);
        CHECK(uhci_send_tds(s, 8, 0x4000, at, len, 3, 9, 2, 64, &tg, &tds) == 3 && tds == 6 && tg == 1);
        CHECK(toggle(&s[0]) == 1 && maxlen(&s[0]) == 64 && s[0].buf == 0x10000);
        CHECK(toggle(&s[1]) == 0 && maxlen(&s[1]) == 36 && s[1].buf == 0x10040);
        CHECK(toggle(&s[2]) == 1 && maxlen(&s[2]) == 64 && s[2].buf == 0x10600);
        CHECK(toggle(&s[3]) == 0 && maxlen(&s[3]) == 64 && s[3].buf == 0x10640);
        CHECK(toggle(&s[4]) == 1 && maxlen(&s[4]) == 0);                       /* (the zero-length one) */
        CHECK(toggle(&s[5]) == 0 && maxlen(&s[5]) == 30 && s[5].buf == 0x10C00);
        for (i = 0; i < 6; i++) {
            CHECK(pid(&s[i]) == USB_PID_OUT && addr(&s[i]) == 9 && (s[i].ctrl & UHCI_TD_ACTIVE));
            CHECK(!(s[i].ctrl & UHCI_TD_IOC) == (i < 5));
            CHECK(s[i].link == (i < 5 ? (0x4000 + (i + 1) * 32) | UHCI_LP_VF : UHCI_LP_T));
        }
        tg = 0, tds = 0;                        /* (room for the first frame's two TDs alone: the second not taken) */
        CHECK(uhci_send_tds(s, 4, 0x4000, at, len, 3, 9, 2, 64, &tg, &tds) == 1 && tds == 2 && tg == 0);
        CHECK((s[1].ctrl & UHCI_TD_IOC) && s[1].link == UHCI_LP_T);
        tg = 0, tds = 0;
        CHECK(uhci_send_tds(s, 1, 0x4000, at, len, 3, 9, 2, 64, &tg, &tds) == 0 && tds == 0 && tg == 0);
    }
    /* usb_idle_step: a second with nothing on its ports, then stopped, once; started at the first sign of a device */
    {
        u8 st = 0;
        u32 since = 100, t;
        int r;
        CHECK(usb_idle_step(&st, &since, 0, 100 + 1023) == USB_IDLE_KEEP && !st);      /* (begun at 100: not yet) */
        CHECK(usb_idle_step(&st, &since, 0, 100 + 1024) == USB_IDLE_STOP && st);
        CHECK(usb_idle_step(&st, &since, 0, 100 + 5000) == USB_IDLE_KEEP && st);       /* (stopped once, not again) */
        CHECK(usb_idle_step(&st, &since, 1, 6000) == USB_IDLE_START && !st && since == 6000);  /* a stick plugged in */
        for (r = 0, t = 6100; t < 6000 + 30 * 1024; t += 102)      /* attached half a minute (GLOS's 100 ms looks): a
                                                   stick on the port, mounted or not, keeps it running */
            r |= usb_idle_step(&st, &since, 1, t);
        CHECK(r == USB_IDLE_KEEP && !st);
        t = 6000 + 30 * 1024;                   /* pulled out after the look at t: a second later stopped again */
        CHECK(usb_idle_step(&st, &since, 1, t) == USB_IDLE_KEEP);
        CHECK(usb_idle_step(&st, &since, 0, t + 1023) == USB_IDLE_KEEP && !st);
        CHECK(usb_idle_step(&st, &since, 0, t + 1024) == USB_IDLE_STOP && st);
        st = 0, since = 0;                      /* busy a moment within the second: the second counts again from it */
        CHECK(usb_idle_step(&st, &since, 0, 1000) == USB_IDLE_KEEP);
        CHECK(usb_idle_step(&st, &since, 1, 1010) == USB_IDLE_KEEP && since == 1010);
        CHECK(usb_idle_step(&st, &since, 0, 2000) == USB_IDLE_KEEP && !st);
        CHECK(usb_idle_step(&st, &since, 0, 1010 + 1024) == USB_IDLE_STOP);
        st = 0, since = 0xFFFFFF00u;            /* the tick count's wrap (48 days at 1024 Hz) */
        CHECK(usb_idle_step(&st, &since, 0, 0x000002FFu) == USB_IDLE_KEEP);
        CHECK(usb_idle_step(&st, &since, 0, 0x00000300u) == USB_IDLE_STOP);
    }
    printf("uhci_test: %d failures\n", fails);
    return fails != 0;
}
