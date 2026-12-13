/* OSC 7801 taken out of a stream of bytes on its way to a terminal (2026-12-13, the Terminal's SFTP pane).
 * GLOS's terminal takes ESC ] 7801 ; ... as GLOS's own word (a machine's screen; SSH.EXE's signed "where I logged
 * in"). What another computer sends must never carry one: SSH.EXE runs its remote's output through this, and the
 * Terminal its session log, so a far side or a file can't even try (docs/v1/apps/term.md, "The SFTP pane").
 * A sequence split across reads is still found. Everything else passes as it came, in order; an ESC that might
 * start one is held until the next bytes say (oscfilt_flush gives it up after a quiet moment). */
#ifndef OSCFILT_H
#define OSCFILT_H

struct oscfilt {
    int state;
    char held[8];                       /* ESC ] and digits seen so far */
    int nheld;
    unsigned dropped;                   /* bytes of the one being dropped (given up after OSCFILT_MAX) */
};
#define OSCFILT_MAX 4096                /* (one that never ends stops being dropped: its start is gone already) */

void oscfilt_init(struct oscfilt *f);
/* in's n bytes filtered into out (room: n + 8): the bytes to send on. */
int oscfilt_run(struct oscfilt *f, const void *in, int n, void *out);
/* What it holds (an ESC, ESC ], some digits) given up as it is: the bytes to send on (room: 8). */
int oscfilt_flush(struct oscfilt *f, void *out);

#endif
