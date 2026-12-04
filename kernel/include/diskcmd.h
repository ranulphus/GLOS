/* The shell's DISK command (kernel/disk/diskcmd.c; docs/v1/shell.md, step S3). */
#ifndef K_DISKCMD_H
#define K_DISKCMD_H
#include "types.h"

struct diskcmd;

/* (S5) Who asked: a command a COMMAND.COM of GLOS's runs (SETUP.EXE's, under GLOS) makes its DOS calls through that
   COMMAND.COM (via, its buffer's size, the flag set when it goes: shsess_dos_via); and what that program gave
   INSTALL in its environment for the new volume's KEYS\ (GLOS_SETUP_PASSWD's line, GLOS_SETUP_SEED's 64 hex
   digits), never said or logged. All zero: the resident stub's calls, nothing given. */
struct diskcmd_from {
    void *via;
    u32 xfer;
    const volatile u8 *gone;
    char passwd[200];
    char seed[72];
};

/* The command's work begun on a thread of its own: args as typed after DISK. kick is called (from that thread)
   when it has said something or ended. NULL: no memory, or another DISK is under way. */
struct diskcmd *diskcmd_start(const char *args, void (*kick)(void), int dd, const struct diskcmd_from *from);
                                        /* dd: the command is DD, args its; from: 0, or who asked (S5) */
u32 diskcmd_read(struct diskcmd *c, char *buf, u32 room);       /* what it has said since the last read */
int diskcmd_done(const struct diskcmd *c, int *code);           /* 1 once it has ended: its exit code (0; 1 it
                                                                   failed or was refused; 2 nothing done: the
                                                                   command wasn't understood, or wants /Y) */
int diskcmd_errors_apart(const struct diskcmd *c);              /* 1: what it says goes to the errors' stream (a DD
                                                                   whose bytes go to the connection) */
u32 diskcmd_data(struct diskcmd *c, u8 *buf, u32 room);         /* ... those bytes: what there is, up to room */
void diskcmd_free(struct diskcmd *c);   /* its reader has done with it, or has gone: the work goes on to its end */

#endif
