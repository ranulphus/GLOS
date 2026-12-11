/* Host test for the parallel ports' printers (kernel/drv/lpt.c; 2026-12-11, GLOS's review): the bytes as the
 * handshake sends them, why a printer stops, a busy one waited for then given up, and who has a port: one printing
 * owner at a time (a machine, or a program of the system VM's), held until its end or 3 s after its last byte;
 * PLIP's link apart. The ports, the BIOS's data area and the clock are the test's (tests/host/lptstub). */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "lpt.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

u8 fake_ports[65536];
static u8 bda[0x500];
static u32 now = 1000;
static char paper[256];
static unsigned npaper;

u8 vm_rd8(u32 lin) { return lin < sizeof bda ? bda[lin] : 0; }
u32 timer_ticks(void) { return now; }
void thread_sleep_until(u32 tick) { if (tick > now) now = tick; }
void kprintf(const char *fmt, ...) { (void)fmt; }
int ksnprintf(char *buf, size_t n, const char *fmt, ...)
{
    va_list a;
    int r;
    va_start(a, fmt);
    r = vsnprintf(buf, n, fmt, a);
    va_end(a);
    return r;
}

void fake_strobe(u16 port, u8 v)        /* LPT1's control port: STROBE on takes the data port's byte */
{
    if (port == 0x37A && (v & 0x01) && npaper < sizeof paper - 1)
        paper[npaper++] = (char)fake_ports[0x378];
}

static void printer(u8 status) { fake_ports[0x379] = status; }  /* (the status port as the printer drives it) */
#define READY 0xD8                      /* not busy, ACK high, paper, selected, no error */

static int put(const void *ctx, u32 tag, const char *s, u32 *done)
{
    return lpt_write(1, ctx, tag, (const u8 *)s, (u32)strlen(s), done, 100);
}

int main(void)
{
    int a, b, sysvm;                    /* (owners: two machines, the system VM) */
    u32 done;
    unsigned long did;

    bda[0x408] = 0x78, bda[0x409] = 0x03;       /* LPT1 at 378h; no LPT2, LPT3 */
    printer(READY);
    CHECK(lpt_base(1) == 0x378 && lpt_base(2) == 0 && lpt_base(4) == 0, "bases %x %x", lpt_base(1), lpt_base(2));
    CHECK(lpt_status(1) == 0x90, "status as INT 17h's: %02x", lpt_status(1));  /* (ACK and ERROR the BIOS's way) */

    /* Bytes by the handshake, in order. */
    CHECK(put(&a, 0, "AB", &done) == LPT_OK && done == 2 && npaper == 2 && !memcmp(paper, "AB", 2), "AB: %u", npaper);
    CHECK(!strcmp(lpt_holder(1), "printing"), "held after: '%s'", lpt_holder(1));

    /* Another owner is refused at once while the first holds the port; the first goes on. */
    CHECK(put(&b, 0, "C", &done) == LPT_E_HELD && done == 0 && npaper == 2, "B refused");
    CHECK(put(&a, 0, "D", &done) == LPT_OK && npaper == 3 && paper[2] == 'D', "A again");

    /* 3 s after its last byte the port is free: the second has it. */
    now += 3 * 1024 + 1;
    CHECK(put(&b, 0, "E", &done) == LPT_OK && paper[3] == 'E', "B after A's 3 s");
    CHECK(put(&a, 0, "x", &done) == LPT_E_HELD, "A refused now");

    /* An owner's end lets it go at once (a machine's: every tag; a machine's program: lpt_print_end). */
    lpt_print_end(&b, 0x1234);
    CHECK(put(&a, 0, "F", &done) == LPT_OK && paper[4] == 'F', "A after B's end");
    lpt_owner_gone(&a, LPT_ANY);
    CHECK(!strcmp(lpt_holder(1), ""), "free after A's: '%s'", lpt_holder(1));

    /* The system VM's programs: each its own owner, by its PSP; one's end lets the other print. */
    CHECK(lpt_print_psp(&sysvm, 1, 0x100, (const unsigned char *)"G", 1, &did) == 0 && did == 1 && paper[5] == 'G',
          "PSP 100h");
    CHECK(lpt_print_psp(&sysvm, 1, 0x200, (const unsigned char *)"y", 1, &did) == LPT_E_HELD && did == 0, "PSP 200h refused");
    CHECK(lpt_print(&a, 1, 0, (const unsigned char *)"y", 1, &did) == LPT_E_HELD, "a machine refused");
    lpt_print_end_psp(&sysvm, 0x100);
    CHECK(lpt_print_psp(&sysvm, 1, 0x200, (const unsigned char *)"H", 1, &did) == 0 && paper[6] == 'H', "PSP 200h after");
    lpt_print_end_psp(&sysvm, 0x200);

    /* PLIP's link: refused while printing holds the port, and printing refused while PLIP has it. */
    CHECK(put(&a, 0, "I", &done) == LPT_OK, "A");
    CHECK(lpt_claim(1, "plip") == LPT_E_HELD, "PLIP refused while A holds it");
    lpt_owner_gone(&a, LPT_ANY);
    CHECK(lpt_claim(1, "plip") == LPT_OK && !strcmp(lpt_holder(1), "plip"), "PLIP's");
    CHECK(put(&b, 0, "z", &done) == LPT_E_HELD && npaper == 8, "printing refused under PLIP");
    lpt_release(1, "plip");
    CHECK(!strcmp(lpt_holder(1), ""), "free after PLIP");

    /* Why a printer stops: out of paper, not selected, its ERROR line; busy longer than the wait: not ready. */
    printer(READY | 0x20);
    CHECK(put(&a, 0, "J", &done) == LPT_E_PAPER && done == 0, "paper");
    printer(READY & ~0x10);
    CHECK(put(&a, 0, "J", &done) == LPT_E_NOT_READY && done == 0, "not selected");
    printer(READY & ~0x08);
    CHECK(put(&a, 0, "J", &done) == LPT_E_FAULT && done == 0, "error line");
    printer(READY & ~0x80);
    {
        u32 t0 = now;
        CHECK(put(&a, 0, "J", &done) == LPT_E_NOT_READY && done == 0 && now - t0 >= 100, "busy: given up after %u ticks",
              now - t0);
    }
    printer(READY);
    CHECK(npaper == 8, "nothing printed while it couldn't take it (%u)", npaper);

    /* No such port: none, and DOS's hook says not ready (the BIOS's time-out). */
    CHECK(lpt_write(2, &a, 0, (const u8 *)"K", 1, &done, 100) == LPT_E_NONE, "no LPT2");
    CHECK(lpt_print(&a, 2, 0, (const unsigned char *)"K", 1, &did) == LPT_E_NOT_READY, "no LPT2: not ready");

    printf("lpt_test: %d failures\n", fails);
    return fails != 0;
}
