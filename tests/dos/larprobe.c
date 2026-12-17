/* LARPROBE: a DPMI client's probe of every LDT selector by LAR and LSL, as DOS/4GW's start does (bench C, 2026-12-17:
 * GLPLAY's DOS4GW.EXE page-faulted in LAR of 1007h, the LDT's 513th entry, one page into its window). Each selector
 * past what the host has given must come back not valid (ZF clear), never fault. Prints the counts and
 * "LARPROBE ok", exit 0. */
#include <stdio.h>

int main(void)
{
    unsigned sel, lar_ok = 0, lsl_ok = 0, last = 0;
    for (sel = 0x0007; sel < 0x10000; sel += 8) {
        unsigned ar = 0, lim = 0;
        unsigned char z1, z2;
        __asm__ volatile("larl %2, %0\n\tsetz %1" : "+r"(ar), "=q"(z1) : "r"(sel) : "cc");
        __asm__ volatile("lsll %2, %0\n\tsetz %1" : "+r"(lim), "=q"(z2) : "r"(sel) : "cc");
        lar_ok += z1;
        lsl_ok += z2;
        if (z1)
            last = sel;
    }
    printf("LARPROBE lar=%u lsl=%u last=%04x\n", lar_ok, lsl_ok, last);
    printf("LARPROBE ok\n");
    return 0;
}
