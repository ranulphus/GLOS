/* DEFRAG's run on a drive of GLOS's own DOS (docs/v1/defrag.md, D2): the engine (fatdefrag.c) on a thread of its
 * own, holding the volume's lock for the whole run (fsv_locked_idle: refused while a file on it is open), after
 * CHKDSK's checker found nothing wrong. Whoever shows it (the shell's DEFRAG, Disk Tools) polls its figures and
 * its map, and may ask it to stop: it stops after the move under way, the volume whole. */
#ifndef K_DEFRAGRUN_H
#define K_DEFRAGRUN_H

#include "types.h"
#include "fatdefrag.h"

enum { DFR_STARTING, DFR_LOOKED, DFR_RUNNING, DFR_DONE, DFR_REFUSED, DFR_FAILED };

struct dfr {
    volatile int state;                 /* DFR_ */
    volatile int stop;                  /* asked to stop (the worker stops after the move under way) */
    volatile int stopped;               /* it did stop before its end (a stop asked after it is no stop) */
    int drive, way, hidden;
    int advice;                         /* (from DFR_LOOKED) fdg_advice's */
    char why[96];                       /* (DFR_REFUSED, DFR_FAILED) what to say */
    struct fdg d;                       /* the engine's state: its figures (read while it runs: words) */
    void *room;
    unsigned char *buf;
    volatile int finished;              /* the worker has let the volume go and ended */
    volatile int orphan;                /* nobody shows it any more: the worker frees it at its end */
};

/* A run begun on drive (0: A:) of GLOS's own DOS: way FDG_LOOK, FDG_FILES or FDG_FULL; 0 with why (no such drive
   GLOS's DOS has, hosted GLOS, no memory). It runs on its own thread; dfr_free once r->finished. */
struct dfr *dfr_start(int drive, int way, int hidden, char *why, u32 room);
/* The map's n cells (fatdefrag.h's FDG_ kinds) as the run has the volume now; 0 before it has looked. */
int dfr_map(struct dfr *r, unsigned char *cells, unsigned long n);
void dfr_free(struct dfr *r);
/* Whoever showed it lets go: freed now if the worker has ended, else stopped and freed by the worker at its end. */
void dfr_let_go(struct dfr *r);

#endif
