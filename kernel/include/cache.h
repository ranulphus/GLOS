/* The disk cache (kernel/drv/cache.c; docs/disk-cache.md). */
#ifndef K_CACHE_H
#define K_CACHE_H
#include "types.h"

struct bootinfo;
struct trapframe;
struct rmregs;

void cache_init(struct bootinfo *bi);   /* after pci_scan: the drives, the mode, INT 13h trapped if on */
void cache_resident(u32 buf_lin);       /* the stub has gone resident: its block buffer (0: none) */
int cache_int13(struct trapframe *from, struct rmregs *r, int kind);
                                        /* an INT 13h (V86: from 0, RM_INT; protected mode: rm_call's): 1 if the
                                           cache made it and r holds what it returns */
int cache_trapping(void);               /* every INT 13h is the cache's to make and nobody else drives the IDE
                                           ports (on, verify, count; not in direct mode, whose program may: other
                                           threads' disk work goes to the VM's thread then) */
u32 cache_last_cmd(u32 *at);             /* (diagnostics) the last command the port watch saw, 0 none */
int cache_busy(void);                   /* inside the BIOS for an INT 13h the cache makes: no kill, no posted work */
void cache_nest_ended(int depth);       /* rm_nest_end: the nested calls from depth on are gone */
void cache_port_out(u16 port, u8 v);    /* a write to a trapped port (vdev.c): a watched IDE command register? */
void cache_direct(int on);              /* a direct-mode session starts (no port watch; misses and writes the
                                           BIOS's) or ends (everything dropped) */
void cache_apply(const char *key, const char *v);      /* [cache] enabled or size changed (config.c) */
void cache_drop(const char *why);       /* every block */
void cache_forget(u32 dl, u32 lba, u32 n);      /* BIOS drive dl's sectors [lba, lba + n) dropped: written past it */
struct ata_dev;
/* The kernel's own file system's sectors (a native boot's volumes, vdos.c), through the cache: 0 or ata.c's error. */
int cache_kread(u32 dl, struct ata_dev *dev, u32 lba, u32 n, u8 *buf);
int cache_kwrite(u32 dl, struct ata_dev *dev, u32 lba, u32 n, const u8 *buf);
u32 cache_stat(char *b, u32 max);       /* glos cache: a line of JSON */
u32 cache_irq_line(char *b, u32 max);   /* (glos irq) the BIOS call the cache is inside, if any */
int disk_busy(void);                    /* (12-30, cnq.c) a disk command may be in flight: a BIOS INT 13h call or GLOS's
                                           IDE driver's; any context, interrupts off too */
u32 cache_lbas(char *b, u32 max);       /* glos cache lbas: count mode's sectors */
u32 cache_kb(void);
void cache_counts(u32 *hits, u32 *misses);      /* (2.33) the reads found and not found */
u32 cache_writes(void);                         /* (2.38) the write calls, since GLOS started */
void cache_end(void);                   /* GLOS leaves: the totals */

/* For kernel/mm/vmm.c, with interrupts off. */
u32 cache_frames(void);                 /* frames it would give back */
u32 cache_reclaim(u32 n);               /* the coldest n blocks' frames back to the bitmap: how many */
int cache_frame_evictable(u32 frame, void *arg);
void cache_evict_frames(u32 first, u32 n);
#endif
