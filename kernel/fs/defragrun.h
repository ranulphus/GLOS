/* DEFRAG's run on a drive of GLOS's own DOS (docs/v1/defrag.md, D2, D3): the engine (fatdefrag.c) on a thread of
 * its own, after CHKDSK's checker found nothing wrong, taking the volume's lock a move at a time (other programs go
 * on between moves; the run looks again when they change the volume; open files stay where they are). Whoever
 * shows it (the shell's DEFRAG, Disk Tools) polls its figures and its map, and may ask it to stop: it stops after
 * the move under way, the volume whole. */
#ifndef K_DEFRAGRUN_H
#define K_DEFRAGRUN_H

#include "types.h"
#include "fatdefrag.h"
#include "kmutex.h"

enum { DFR_STARTING, DFR_LOOKED, DFR_RUNNING, DFR_DONE, DFR_REFUSED, DFR_FAILED };

struct dfr_ask;

struct dfr {
    volatile int state;                 /* DFR_ */
    volatile int stop;                  /* asked to stop (the worker stops after the move under way) */
    volatile int stopped;               /* it did stop before its end (a stop asked after it is no stop) */
    int drive, way, hidden;
    int advice;                         /* (from DFR_LOOKED) fdg_advice's */
    char why[96];                       /* (DFR_REFUSED, DFR_FAILED) what to say */
    struct fdg d;                       /* the engine's state: its figures (read while it runs: words) */
    void *room;
    unsigned long room_bytes;
    unsigned char *buf;
    struct kmutex mx;                   /* the table: a step, or a look again, against the map's and a name's readers */
    unsigned long changes;              /* the volume's count of content written after its own last move */
    const char *volatile where;         /* (its thread's place, for a run that makes no headway: the stream says) */
    struct thread *thread;
    int looked, last_look;
    volatile int finished;              /* the run is over, its figures final (its thread stays for asks) */
    volatile int orphan;                /* nobody shows it any more: its thread frees it and ends */
    struct dfr_ask *volatile ask;       /* (D3) an app's call's map or name, for its thread to make between moves */
    struct waitq wq;                    /* ... the run over, its thread waits here for one, or to be let go */
    struct kmutex ask_mx;               /* (one ask at a time) */
    u32 t0;                             /* the tick it began at */
};

/* A run begun on drive (0: A:) of GLOS's own DOS: way FDG_LOOK, FDG_FILES or FDG_FULL; 0 with why (no such drive
   GLOS's DOS has, hosted GLOS, no memory). It runs on its own thread; dfr_free once r->finished. */
struct dfr *dfr_start(int drive, int way, int hidden, char *why, u32 room);
/* The map's n cells (fatdefrag.h's FDG_ kinds) as the run has the volume now; 0 before it has looked. */
int dfr_map(struct dfr *r, unsigned char *cells, unsigned long n);
void dfr_free(struct dfr *r);
/* Whoever showed it lets go: a run still going stops after the move under way; its thread frees it and ends. */
void dfr_let_go(struct dfr *r);
/* (D3: for an app's call, which runs with interrupts off) dfr_map, or the path of the file in a map cell (fdg_name),
   made by the run's own thread between moves (a volume's clusters may be millions; one thread for the run, not
   one a call: a dead thread's memory waits for an idle CPU, which a run doesn't leave) and waited for. 0, or -1
   (not looked at yet, nothing there). */
int dfr_map_wait(struct dfr *r, unsigned char *cells, unsigned long n);
int dfr_name_wait(struct dfr *r, unsigned long cell, unsigned long cells, char *out, unsigned long room);

#endif
