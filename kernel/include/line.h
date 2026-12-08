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
#endif

#endif
