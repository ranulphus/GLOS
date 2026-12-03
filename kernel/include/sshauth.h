/* Password logins and the host key made at first start (the owner, 2026-12-03; kernel/ssh/sshauth.c). */
#ifndef GLOS_SSHAUTH_H
#define GLOS_SSHAUTH_H
#include "types.h"

void sshauth_load(void);                        /* (the config thread, DOS held) KEYS\PASSWD read */
void sshauth_hostkey_first(void);               /* (the config thread) the host key made, if sshd wants one now */
int sshauth_due(void);                          /* ... and whether it does (the config thread wakes for it) */
/* (the SSH thread) 1 right, 0 wrong, -1 passwords not taken now; pw NULL: 1 if they are taken now. */
int sshauth_password(u32 ip, const u8 *pw, u32 len);
int sshauth_held(u32 ip);                       /* (any context) an address that kept guessing, waiting its 30 s */

/* sshd.c's side */
int sshd_hostkey_wanted(int *seeded);           /* 1 if GLOS started with no KEYS\HOSTKEY (seeded: KEYS\SEED.BIN was there) */
void sshd_hostkey(const u8 sk[64], const u8 pk[32]);    /* the key made: SSH takes connections from now on */
#endif
