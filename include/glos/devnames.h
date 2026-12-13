/* DOS's device names, one list for GLOS (2026-12-13, GLOS's review of the SFTP pane): GLOS's DOS answers to the
 * first (kernel/ndos/dos21.c: each with the device it is), and a name made for a file from another computer, an
 * archive or the web is never one of either (apps/shared/arc.c's arc_dos_part, which Files and the Terminal's
 * SFTP pane use). A device added to GLOS's DOS here is refused in fetched names at once.
 *
 * GLOS_DOS_DEVICES(X): X(name, kind), kind one of CON NUL AUX PRN LPT2 LPT3 (dos21.c's DOS_DEV_ ## kind).
 * GLOS_DOS_DEVICES_ELSEWHERE(X): X(name): names other DOSes (MS-DOS's own, a DOS in a machine, its drivers) treat
 * as devices, which GLOS's DOS doesn't, but a file of that name would trouble them. */
#ifndef GLOS_DEVNAMES_H
#define GLOS_DEVNAMES_H

#define GLOS_DOS_DEVICES(X)                                                                                         \
    X("CON", CON) X("NUL", NUL) X("AUX", AUX) X("COM1", AUX) X("PRN", PRN) X("LPT1", PRN) X("LPT2", LPT2)           \
    X("LPT3", LPT3) X("EMMXXXX0", NUL)

#define GLOS_DOS_DEVICES_ELSEWHERE(X)                                                                               \
    X("CLOCK$") X("CONFIG$") X("COM2") X("COM3") X("COM4") X("COM5") X("COM6") X("COM7") X("COM8") X("COM9")       \
    X("LPT4") X("LPT5") X("LPT6") X("LPT7") X("LPT8") X("LPT9") X("XMSXXXX0")

#endif
