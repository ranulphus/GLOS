/* The kmap window's slots (vmm.c's kmap and kunmap): which are held, from a kmap until its kunmap.
   Pure, so the host test (tests/host/kslots_test.c) runs it; the caller keeps interrupts off around each call. */
#ifndef KSLOTS_H
#define KSLOTS_H

#include "types.h"

#define KSLOTS 1024                             /* (the kmap window: one page table) */

struct kslots {
    u32 held[KSLOTS / 32];
    u32 next;                                   /* where the next search starts: past the last slot taken, so a
                                                   page just given back is not the next one taken */
    u32 n, peak;                                /* held now; the most ever held at once (glos mem) */
};

int kslots_take(struct kslots *k);              /* a slot no one holds, now held; -1 when every slot is held */
int kslots_give(struct kslots *k, u32 slot);    /* 0; -1 for a slot that was not held (a kunmap twice) */

#endif
