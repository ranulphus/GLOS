/* Host test for kernel/ndos/started.c: the program a user started, from a running PSP. A bound DOS/4GW game (its
 * code in the DOS4GW.EXE its stub starts: the game named), a batch file's line (COMMAND.COM, then the game, then
 * DOS4GW: the game), COMMAND.COM alone (none), a loop (none), no environment (the memory block's name). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../kernel/ndos/started.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static unsigned char *mem;
static unsigned char rd(void *ctx, unsigned long lin) { (void)ctx; return lin < 0x100000 ? mem[lin] : 0; }
static void w16(unsigned long at, unsigned v) { mem[at] = (unsigned char)v, mem[at + 1] = (unsigned char)(v >> 8); }

/* A PSP at seg with its parent, an environment at env (0: none) ending with path, and its memory block's name. */
static void prog(unsigned seg, unsigned parent, unsigned env, const char *path, const char *mcb)
{
    unsigned long p = (unsigned long)seg * 16, e = (unsigned long)env * 16, m = ((unsigned long)seg - 1) * 16 + 8;
    w16(p + 0x16, parent);
    w16(p + 0x2C, env);
    memset(mem + m, 0, 8);
    memcpy(mem + m, mcb, strlen(mcb));
    if (env) {
        static const char vars[] = "PATH=C:\\GLOS\0COMSPEC=C:\\GLOS\\COMMAND.COM\0";
        memcpy(mem + e, vars, sizeof vars);     /* (its strings, then the second NUL: sizeof's own) */
        w16(e + sizeof vars, 1);
        strcpy((char *)mem + e + sizeof vars + 2, path);
    }
}

int main(void)
{
    char n[16];
    mem = calloc(1, 0x100000);
    if (!mem)
        return 1;

    /* a bound DOS/4GW game started by the session (root 007C): its stub's child is DOS4GW.EXE */
    prog(0x1000, 0x007C, 0x0F00, "C:\\GAMES\\DUKE3D\\DUKE3D.EXE", "DUKE3D");
    prog(0x2000, 0x1000, 0x1F00, "C:\\GAMES\\DUKE3D\\DOS4GW.EXE", "DOS4GW");
    CHECK(dos_started_prog(rd, 0, 0x2000, 0x007C, n, sizeof n) == 0 && !strcmp(n, "DUKE3D.EXE"));
    CHECK(dos_started_prog(rd, 0, 0x1000, 0x007C, n, sizeof n) == 0 && !strcmp(n, "DUKE3D.EXE"));

    /* a batch file's line: COMMAND.COM, the game it started, the game's DOS4GW */
    prog(0x3000, 0x007C, 0x2F00, "C:\\GLOS\\COMMAND.COM", "COMMAND");
    prog(0x4000, 0x3000, 0x3F00, "D:\\DUKE\\GAME.EXE", "GAME");
    prog(0x5000, 0x4000, 0x4F00, "D:\\DUKE\\DOS4GW.EXE", "DOS4GW");
    CHECK(dos_started_prog(rd, 0, 0x5000, 0x007C, n, sizeof n) == 0 && !strcmp(n, "GAME.EXE"));
    CHECK(dos_started_prog(rd, 0, 0x4000, 0x007C, n, sizeof n) == 0 && !strcmp(n, "GAME.EXE"));
    CHECK(dos_started_prog(rd, 0, 0x3000, 0x007C, n, sizeof n) == -1);      /* (COMMAND.COM itself: none) */

    /* a loop (two PSPs each the other's parent) and a self-parent not under the root: none */
    prog(0x6000, 0x7000, 0, "", "A");
    prog(0x7000, 0x6000, 0, "", "B");
    CHECK(dos_started_prog(rd, 0, 0x6000, 0x007C, n, sizeof n) == -1);
    prog(0x8000, 0x8000, 0, "", "SHELL");
    CHECK(dos_started_prog(rd, 0, 0x8000, 0x007C, n, sizeof n) == -1);

    /* no environment: the memory block's name, no extension */
    prog(0x9000, 0x007C, 0, "", "IFTEST");
    CHECK(dos_started_prog(rd, 0, 0x9000, 0x007C, n, sizeof n) == 0 && !strcmp(n, "IFTEST"));

    printf("started_test: %d failures\n", fails);
    free(mem);
    return fails != 0;
}
