/* SERECHO (usb-plan.md U9, 2026-12-06): a machine's COM2 on the PC's own COM2 (`glos com real 2` before the machine
 * starts), as a terminal program has it: 9600 8N1 with the FIFOs, DTR, RTS and OUT2 up; "SERECHO ready" sent by
 * polling the line status; a line from the far end received by IRQ 3 (receive and time-out interrupts), up to 20
 * seconds; "PONG <its word>" sent back; the modem lines as the far end's cable has them.
 *
 * Lines: "SERECHO got=<line> msr=<MSR> irqs=<n>", then "SERECHO end bad=N"; the exit code is N. */
#include <conio.h>
#include <dos.h>
#include <stdio.h>
#include <string.h>

#define C2 0x2F8

static volatile char line[80];
static volatile unsigned n_in, done, irqs;
static void (__interrupt __far *old0b)(void);

static unsigned long ticks(void) { return *(volatile unsigned long __far *)MK_FP(0x40, 0x6C); }

static void __interrupt __far isr0b(void)
{
    unsigned char iir;
    int guard = 0;
    irqs++;
    while (!((iir = (unsigned char)inp(C2 + 2)) & 1) && ++guard < 32) {
        if ((iir & 0x0E) == 0x04 || (iir & 0x0E) == 0x0C) {
            while (inp(C2 + 5) & 1) {
                char c = (char)inp(C2);
                if (c == '\n' || c == '\r') {
                    if (n_in)
                        done = 1;
                } else if (!done && n_in < sizeof line - 1) {
                    line[n_in++] = c;
                }
            }
        } else if ((iir & 0x0E) == 0x06) {
            inp(C2 + 5);
        } else {
            inp(C2 + 6);
        }
    }
    outp(0x20, 0x20);
}

static void say(const char *s)
{
    unsigned long t0 = ticks();
    for (; *s; s++) {
        while (!(inp(C2 + 5) & 0x20) && ticks() - t0 < 36)
            ;
        outp(C2, *s);
    }
}

int main(void)
{
    char reply[96], copy[80];
    unsigned long t0;
    unsigned mask, msr;
    int bad = 0;

    outp(C2 + 1, 0);
    outp(C2 + 3, 0x80);
    outp(C2, 12);                               /* 9600 */
    outp(C2 + 1, 0);
    outp(C2 + 3, 0x03);
    outp(C2 + 2, 0x87);                         /* FIFOs, receive trigger 8 */
    outp(C2 + 4, 0x0B);                         /* DTR, RTS, OUT2 */
    while (inp(C2 + 5) & 1)
        inp(C2);
    old0b = _dos_getvect(0x0B);
    _dos_setvect(0x0B, isr0b);
    mask = inp(0x21);
    outp(0x21, mask & ~0x08);
    outp(C2 + 1, 0x01);                         /* receive interrupts */
    _enable();
    say("SERECHO ready\r\n");
    t0 = ticks();
    while (!done && ticks() - t0 < 364)
        ;
    outp(C2 + 1, 0);
    _disable();
    memcpy(copy, (const char *)line, sizeof copy);
    copy[n_in < sizeof copy ? n_in : sizeof copy - 1] = 0;
    _enable();
    msr = inp(C2 + 6);
    if (!done || strncmp(copy, "PING ", 5) != 0)
        bad++;
    else {
        sprintf(reply, "PONG %s\r\n", copy + 5);
        say(reply);
        t0 = ticks();
        while (!(inp(C2 + 5) & 0x40) && ticks() - t0 < 36)
            ;                                   /* (all of it out before the port is left) */
    }
    outp(0x21, mask);
    outp(C2 + 4, 0);
    _dos_setvect(0x0B, old0b);
    printf("SERECHO got=%s msr=%02x irqs=%u\n", copy, msr, irqs);
    printf("SERECHO end bad=%d\n", bad);
    return bad;
}
