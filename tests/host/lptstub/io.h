/* lptstub/io.h - port I/O for lpt_test.c: an array of ports; the data port's byte kept as printed at each STROBE. */
#ifndef K_IO_H
#define K_IO_H
#include "types.h"
extern u8 fake_ports[65536];
void fake_strobe(u16 port, u8 v);       /* (the test's: a write to a control port) */
static inline u8 inb(u16 p) { return fake_ports[p]; }
static inline void outb(u16 p, u8 v) { fake_ports[p] = v; fake_strobe(p, v); }
static inline u32 irq_save(void) { return 0; }
static inline void irq_restore(u32 f) { (void)f; }
#endif
