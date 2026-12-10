/* D4GHI: a DOS/4GW program (Open Watcom's 32-bit C, bound to DOS4GW.EXE's stub), as the games that use DOS/4GW are:
 * its stub starts DOS4GW.EXE, whose loader (DOS/16M) sets the program up. Says its arguments; writes two of the
 * VGA DAC's entries (250 and 251, unused by a text mode) by REP OUTSB to 3C9h and reads them back by REP INSB, as
 * games set their palettes; ends with code 3 if they read back alike, 4 if not.
 * (2026-12-10, in a machine: DOS/16M's search of the vector table for two vectors alike never ended until the vectors
 * nothing answers shared one IRET, kernel/vm/ndm.c; and a client's REP OUTSB faulted until the DPMI host's #GP
 * handled INS/OUTS for machines, kernel/dpmi/host.c: original Duke v1.5's VBE_setPalette. jobs.py's dos4g_case) */
#include <stdio.h>
#include <conio.h>

void rep_outsb(const void *p, unsigned n, unsigned port);
#pragma aux rep_outsb = "cld" "rep outsb" parm [esi] [ecx] [edx] modify [esi ecx];
void rep_insb(void *p, unsigned n, unsigned port);
#pragma aux rep_insb = "cld" "rep insb" parm [edi] [ecx] [edx] modify [edi ecx];

int main(int argc, char **argv)
{
    static const unsigned char want[6] = { 1, 2, 3, 61, 62, 63 };
    unsigned char got[6] = { 0 };
    int i, ok = 1;

    printf("D4GHI hello argc=%d arg=%s\n", argc, argc > 1 ? argv[1] : "-");
    outp(0x3C8, 250);
    rep_outsb(want, sizeof want, 0x3C9);
    outp(0x3C7, 250);
    rep_insb(got, sizeof got, 0x3C9);
    for (i = 0; i < 6; i++)
        if ((got[i] & 0x3F) != want[i])
            ok = 0;
    printf("D4GHI dac=%s %u %u %u %u %u %u\n", ok ? "ok" : "bad", got[0], got[1], got[2], got[3], got[4], got[5]);
    return ok ? 3 : 4;
}
