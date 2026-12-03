/* The DOS server's requests on a thread of their own, natively (kernel/dos/dosnat.c; docs/v1/native-dos.md,
 * hosted mode's end, step 3). */
#ifndef K_DOSNAT_H
#define K_DOSNAT_H
#include "dos.h"

struct dosnat;

struct dosnat *dosnat_open(void);               /* 0 unless a native boot's DOS is up (then: the DOS server) */
int dosnat_has(struct dosnat *x, const char *dos_path);    /* 1: "C:\..." is on a drive it reaches */
u32 dosnat_xfer_size(struct dosnat *x);         /* its transfer buffer's bytes */
int dosnat_post(struct dosnat *x, struct dos_req *q);       /* as dos_post: queued, the ssh thread told at its end */
void dosnat_close(struct dosnat *x);            /* no request of its under way: its files closed, it goes */

#endif
