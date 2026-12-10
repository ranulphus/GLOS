/* D4GHI: a DOS/4GW program (Open Watcom's 32-bit C, bound to DOS4GW.EXE's stub), as the games that use DOS/4GW are:
 * its stub starts DOS4GW.EXE, whose loader (DOS/16M) sets the program up. Says its arguments, ends with code 3.
 * (2026-12-10: in a machine, DOS/16M's search of the vector table for two vectors alike never ended until the
 * vectors nothing answers shared one IRET: kernel/vm/ndm.c; jobs.py's dos4g_case) */
#include <stdio.h>

int main(int argc, char **argv)
{
    printf("D4GHI hello argc=%d arg=%s\n", argc, argc > 1 ? argv[1] : "-");
    return 3;
}
