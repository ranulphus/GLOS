/* The PC's COM1-COM4 as GLOS sees them (U9: docs/v1/usb-plan.md; the owner's model, 2026-12-08: as Windows' Device
 * Manager gives a USB serial port a COM number). COMn is the PC's own UART where the BIOS lists one (40:00h) and
 * the Devices page hasn't turned it off ([devices] off: comN); otherwise a USB RS232 adapter's, by its line's
 * setting ([usb] serialN = auto, none or COM1-COM4: auto the lowest number nobody has). Everything that names a
 * port by COMn takes it from here: a machine's `serial = COMn` (ndm.c), and next the cable link and the Terminal's
 * serial sessions. */
#ifndef K_LINE_H
#define K_LINE_H

#define LINE_USB  4                     /* USB lines (usbline.h's USB_LINES) */
#define LINE_AUTO 0                     /* a line's setting: the lowest number free */
#define LINE_NONE (-1)                  /* ... no COM number */

/* Who has each COM number (plain C: lineassign.c). real[k]: the PC's own COMk+1 is there and on; want[i]: USB line
   i+1's setting (LINE_AUTO, LINE_NONE, or 1-4); present[i]: it is plugged in. Out: com_of[i] the COM number line
   i+1 has (0: none), line_of[k] the USB line that is COMk+1 (0: none, or the PC's own). A fixed choice a real port
   or an earlier line already has falls back to auto. */
void line_assign(const int real[4], const int want[LINE_USB], const int present[LINE_USB], int com_of[LINE_USB],
                 int line_of[4]);

#ifdef K_TYPES_H
/* (the kernel's: line.c) What the PC's COMn is now: -1 its own UART, n USB line n, 0 nothing. */
int line_com(u32 com);
/* The COM number USB line n has now (0: none). */
u32 line_com_of(u32 n);
/* glos usb's lines for the PC's COM ports (what each number is) */
u32 line_stat(char *b, u32 room);

/* (U9: the Terminal's serial sessions and NET's SERIAL, API 2.10; the cable link) A line opened by its COM number,
   whatever that is now: the PC's own UART (uart.c's app line, or the cable's own: LINE_PC, LINE_CABLE) or a USB
   adapter's (its number, 1-4). What it is in *h, for the calls after. 0; -1: no such port; -2: in use; -3: a speed
   or a frame it can't have; -4: no memory. kick() is called (with interrupts off) when bytes have come in, and when
   there is room to send again. */
#define LINE_PC    (-1)
#define LINE_CABLE (-2)
struct uart_setup;
int line_open(u32 com, const struct uart_setup *su, void (*kick)(void), int *h);
/* ... the cable link's (slip.c): the PC's own UART by uart_open, its interrupt woken at byte wake_on (SLIP's END),
   or a USB adapter's at 8N1 with no flow control */
int line_open_cable(u32 com, u32 baud, u8 wake_on, void (*kick)(void), int *h);
void line_close(int h);
u32 line_read(int h, u8 *buf, u32 room);
u32 line_room(int h);
void line_write(int h, const u8 *d, u32 n);    /* no more than line_room() */
int line_idle(int h);                           /* 1: all written has gone out */
u32 line_lines(int h);                          /* UART_LINE_s */
void line_set(int h, u32 dtr, u32 rts);
void line_break(int h, int on);
#endif

#endif
