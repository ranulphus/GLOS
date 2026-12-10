/* The program a user started, from a running one's PSP (the direct-mode learner's: kernel/vm/session.c, and a
 * native machine's, ndm.c). Plain C over a byte reader, host-tested (tests/host/started_test.c). */
#ifndef K_NDOS_STARTED_H
#define K_NDOS_STARTED_H

/* Up the PSPs' parent chain (PSP:16h) from psp to the one whose parent is `parent` (the session's or the machine's
   root): that program, unless it is COMMAND.COM, then the one just below it (what a batch file's line started).
   Its name in out, upper case: the last part of the path at its environment's end (PSP:2Ch, after the double NUL
   and a word: DUKE3D.EXE), else its memory block's 8 characters (no extension). 0; -1 none (a loop, a chain longer
   than 16, nothing below COMMAND.COM). rd(ctx, lin) is a byte at linear address lin. */
int dos_started_prog(unsigned char (*rd)(void *ctx, unsigned long lin), void *ctx, unsigned psp, unsigned parent,
                     char *out, unsigned room);

#endif
