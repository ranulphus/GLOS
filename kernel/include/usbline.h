/* USB RS232 adapters as GLOS's lines USB1-USB4 (U9: docs/v1/usb-plan.md; kernel/drv/usbline.c), with the calls
 * uart.c's app line has (uart.h), so that a line's users take either. An adapter is numbered as it comes (the first
 * free number); one pulled out while open keeps its number until closed, and its calls then answer as a line with
 * nothing on it. The device is only ever reached from the USB thread: a call here queues what it asks and wakes
 * that thread, never waits on the bus (but open, which waits for the line's first settings to be taken). */
#ifndef K_USBLINE_H
#define K_USBLINE_H
#include "types.h"
#include "uart.h"

#define USB_LINES 4

int usb_line_present(u32 n);                    /* 1: USBn is an adapter there now */
/* 0; -1: no such adapter, or it refused its settings; -2: open already; -3: a speed or frame it can't have.
   kick() is called (from the USB thread, with interrupts off: as uart.c's app line calls it from its interrupt)
   when bytes have come, and when there is room to send again. */
int usb_line_open(u32 n, const struct uart_setup *su, void (*kick)(void));
void usb_line_close(u32 n);
u32 usb_line_read(u32 n, u8 *buf, u32 room);
u32 usb_line_room(u32 n);
void usb_line_write(u32 n, const u8 *d, u32 len);       /* no more than usb_line_room() */
int usb_line_idle(u32 n);                       /* 1: all written has gone to the adapter */
u32 usb_line_lines(u32 n);                      /* UART_LINE_s: this side's DTR and RTS, the far side's as last said */
void usb_line_set(u32 n, u32 dtr, u32 rts);
void usb_line_break(u32 n, int on);
/* As uart_app_speed: lcr's bits 0-5 (length, stop, parity); the speed the adapter gives in *got. 0, or -1. */
int usb_line_speed(u32 n, u32 baud, u8 lcr, u32 *got);
u8 usb_line_errors(u32 n);                      /* OE 02h, PE 04h, FE 08h, BI 10h since the last call, then cleared */
u32 usb_line_stat(char *b, u32 room);           /* glos usb's lines for them */
/* glos usb line N BAUD [TEXT [MS]] (a test: the line opened, TEXT sent, what comes in for MS read, closed): the
   result's line into b. 0, or -1. */
int usb_line_test(u32 n, u32 baud, const char *text, u32 ms, char *b, u32 room);

/* (kernel/drv/uhci.c's side, its USB thread's) */
int usbline_attach(int dev, int kind, int variant, int iface, u32 maxp, u32 where);   /* an adapter come: its line (1..), 0 none */
void usbline_detach(int line);
int usbline_rx(int line, const u8 *p, u32 len); /* a packet in; 1: its pipe held (no room for another yet) */
void usbline_service(void);                     /* the thread's round: requests, packets out, held pipes */

#endif
