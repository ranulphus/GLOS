/* divtrap: a program's own divide-error handler (INT 00h) catches its divides by zero and the program goes on, as
 * on DOS and on a real-mode CPU (2026-12-24: Car & Driver's 3D code recovers from an overflowing projection so, and
 * GLOS's machines ended it instead). The handler steps over the 2-byte DIV BX: the fault's IP must be the DIV's
 * own, as a 286 and later push it, or the program's next instruction is skipped and its answer is wrong.
 * Prints HX-DIVTRAP caught=N right=N and ends 0 if all three were caught and answered right. */
#include <dos.h>
#include <stdio.h>

static volatile int caught;
static void (__interrupt __far *old0)(void);

static void __interrupt __far on_div(union INTPACK r)
{
    caught++;
    r.w.ip += 2;                                /* (past DIV BX: F7 F3) */
}

static unsigned divide_by_zero(unsigned a)
{
    unsigned r;
    _asm {
        mov ax, a
        xor dx, dx
        xor bx, bx
        div bx
        mov r, ax
    }
    return r;                                   /* (AX as it was: the DIV never finished) */
}

int main(void)
{
    int i, right = 0;
    old0 = _dos_getvect(0);
    _dos_setvect(0, on_div);
    for (i = 0; i < 3; i++)
        if (divide_by_zero(1234u + (unsigned)i) == 1234u + (unsigned)i)
            right++;
    _dos_setvect(0, old0);
    printf("HX-DIVTRAP caught=%d right=%d\n", caught, right);
    return caught == 3 && right == 3 ? 0 : 1;
}
