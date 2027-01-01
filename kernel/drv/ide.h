/* GLOS's own IDE driver (docs/v1/native-dos.md, N1c): the channels, kernel/drv/ata.c over them. */
#ifndef K_IDE_H
#define K_IDE_H

#include "ata.h"

/* The channels found and their devices asked (once; again after ide_forget). own: ATA_PROBE_OWN (GLOS alone
   drives them) or 0 (the BIOS beside, which goes on driving them too: vdos.c's and the cache's probes). How many
   ATA disks were found. */
int ide_probe(int own);
/* While on, the calling thread's waits for a disk leave the processor to other threads (interrupts on; after 64
   looks at the clock within a tick, asleep to the next) rather than keeping it: for the VM's thread in a call of
   GLOS's own DOS (kernel/vm/vdos.c), which is long and which nothing else waits behind. Off (the disk cache's
   INT 13h, in a trap's path): as before. */
void ide_patient(int on);
/* A patient wait's two calls out (0: none), the system VM's DOS's: fn at every look at the clock (it takes its
   waiting interrupts there); nap for the sleep to the next tick (it sleeps where an interrupt wakes it). */
void ide_wait_hook(void (*fn)(void), void (*nap)(void));
/* The channels held by the caller (on) or given back (off), as GLOS's own commands hold them: for the BIOS's own
   INT 13h on a hard disk (kernel/drv/cache.c), so that no thread's command of GLOS's is in the middle of one on
   the same channel meanwhile (N6a: native machines read their disks from their own threads). Counted. */
void ide_hold(int on);
int ide_hold_for(unsigned ms);              /* (12-30) the hold within ms: 0 held (ide_hold(0) ends it), -1 not */
int ide_reset_busy(void);                   /* (2027-01-01) ATA soft reset on each channel whose drive reads busy */
int ide_sata_ipm_off(void);                 /* (2027-01-01) a VIA VT6420 family's SATA links kept out of partial and
                                               slumber (SControl IPM 3): the ports changed, -1 the hold not had */
void ide_note(const struct ata_dev *d, unsigned resets0, int writing, unsigned long lba, unsigned long n);
                                                /* after a call: a timeout it had, in the log */
unsigned ide_hold_depth(void);           /* (diagnostics) the hold's depth; bit 31: this thread's */
const char *ide_holder(void);            /* (diagnostics) its holder thread's name, or "-" */
/* Every channel's drive interrupt given back (device control 0: nIEN off), for a restart: GLOS's driver holds it
   off, and a keyboard controller's reset restarts the CPU alone, so the BIOS's own INT 13h, which waits for the
   drive's interrupt, would wait for ever on the warm start after (the P3, 2026-12-01). */
void ide_release(void);
/* Device i (0 ...), or 0 past the last; present ones and absent alike. */
struct ata_dev *ide_dev(int i);
/* An ATA error as INT 13h's status (AH): 10h a bad sector, 04h not found, CCh a write fault, 80h a time out ... */
unsigned ide_bios_error(const struct ata_dev *d, int r);

#endif
