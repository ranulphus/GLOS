/* The program a user started (started.h). A bound DOS/4GW program's code runs in the DOS4GW.EXE its stub starts, so
 * the running PSP's own name is the extender's (DOS Ports' original Duke, 2026-12-10): the user's program is the one
 * at the top of the chain under the session's root, or, under a COMMAND.COM there (a batch file's line), the one it
 * started. Never the batch file: its runner would learn for everything it runs. */
#include "started.h"

static unsigned rd16(unsigned char (*rd)(void *, unsigned long), void *ctx, unsigned long lin)
{
    return rd(ctx, lin) | (unsigned)rd(ctx, lin + 1) << 8;
}

static unsigned char upper(unsigned char c) { return c >= 'a' && c <= 'z' ? (unsigned char)(c - 32) : c; }

/* Its name: the environment's trailing path's last part, else the memory block's. 0, or -1. */
static int name_of(unsigned char (*rd)(void *, unsigned long), void *ctx, unsigned psp, char *out, unsigned room)
{
    unsigned env = rd16(rd, ctx, (unsigned long)psp * 16 + 0x2C), i, n = 0;
    unsigned long at, start = 0;

    if (!room)
        return -1;
    if (env) {
        at = (unsigned long)env * 16;
        for (i = 0; i < 4096 && !(rd(ctx, at) == 0 && rd(ctx, at + 1) == 0); i++, at++) ;
        if (i < 4096 && rd16(rd, ctx, at + 2) >= 1) {         /* (4 KB at most: the watchdog's tick reads it; a
                                                   larger environment's program goes by its block's name) */
            unsigned long p = at + 4;
            for (i = 0; i < 128 && rd(ctx, p + i); i++)
                if (rd(ctx, p + i) == '\\' || rd(ctx, p + i) == ':' || rd(ctx, p + i) == '/')
                    start = p + i + 1;
            if (!start)
                start = p;
            for (n = 0; n + 1 < room && n < 12 && rd(ctx, start + n); n++)
                out[n] = (char)upper(rd(ctx, start + n));
            if (rd(ctx, start + n))             /* (more than 8.3: not a DOS name, the block's instead) */
                n = 0;
        }
    }
    if (!n) {
        at = ((unsigned long)psp - 1) * 16 + 8;
        for (n = 0; n < 8 && n + 1 < room && rd(ctx, at + n) && rd(ctx, at + n) != ' '; n++)
            out[n] = (char)upper(rd(ctx, at + n));
    }
    out[n] = 0;
    return n ? 0 : -1;
}

static int is_command(const char *n)
{
    const char *c = "COMMAND";
    unsigned i;
    for (i = 0; c[i]; i++)
        if (n[i] != c[i])
            return 0;
    return !n[i] || (n[i] == '.' && n[i + 1] == 'C' && n[i + 2] == 'O' && n[i + 3] == 'M' && !n[i + 4]);
}

int dos_started_prog(unsigned char (*rd)(void *ctx, unsigned long lin), void *ctx, unsigned psp, unsigned parent,
                     char *out, unsigned room)
{
    unsigned p = psp, below = 0, hops;

    for (hops = 0; hops < 16; hops++) {
        unsigned par = rd16(rd, ctx, (unsigned long)p * 16 + 0x16);
        if (par == parent)
            break;                              /* (p is the root's child: the top) */
        if (par == p || !par)
            return -1;                          /* (a loop, or no parent: not under this root) */
        below = p;
        p = par;
    }
    if (hops == 16 || name_of(rd, ctx, p, out, room) != 0)
        return -1;
    if (is_command(out)) {                      /* (a batch file's line: what it started) */
        if (!below || name_of(rd, ctx, below, out, room) != 0 || is_command(out))
            return -1;
    }
    return 0;
}
