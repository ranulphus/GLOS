/* RMCBBENCH: what a real-mode callback (DPMI 0303h) costs, from real mode, as DOS-Ports' Car & Driver host makes
 * ~360 a frame (2026-12-29: 19.8 us each on bench A's PII under GLOS, 2.5 us on plain DOS in 86Box). A routine in
 * DOS memory far-calls the callback N times (its handler does nothing but the RETF's return); the same loop
 * far-calling a RETF in real mode is the loop's own cost. One 0301h call runs each loop; uclock() (the PIT)
 * around it, and RDTSC where CPUID says there is a TSC (not a 486).
 * Prints "RMCB-BENCH n=N callback=U ns each [C cycles], loop=L ns each [C cycles], handler calls=N". */
#include <dpmi.h>
#include <go32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/farptr.h>
#include <sys/movedata.h>
#include <time.h>

static __dpmi_regs cb_regs;
static volatile unsigned long calls;

static void handler(__dpmi_regs *r)
{
    (void)r;
    calls++;
}

static int has_tsc;

static unsigned long long tsc(void)
{
    unsigned long lo, hi;
    if (!has_tsc)
        return 0;
    __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
    return (unsigned long long)hi << 32 | lo;
}

static int tsc_present(void)
{
    unsigned long a, b, c, d, f0, f1;
    __asm__ __volatile__("pushfl; popl %0; movl %0, %1; xorl $0x200000, %0; pushl %0; popfl; pushfl; popl %0; "
                         "pushl %1; popfl" : "=&r"(f1), "=&r"(f0));
    if (!((f0 ^ f1) & 0x200000))
        return 0;                               /* no CPUID */
    __asm__ __volatile__("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1));
    return (d >> 4) & 1;
}

/* The real-mode loop at seg:0: CX times CALL FAR [CS:ptr], then RETF; ptr at offset 0x20, a RETF at 0x1F. */
static const unsigned char loop_code[] = {
    0x2E, 0xFF, 0x1E, 0x20, 0x00,       /* l: call far [cs:0020h] */
    0xE2, 0xF9,                         /*    loop l */
    0xCB,                               /*    retf */
};

static unsigned long run(unsigned seg, unsigned short n)
{
    __dpmi_regs r;
    memset(&r, 0, sizeof r);
    r.x.cs = seg, r.x.ip = 0, r.x.cx = n;
    __dpmi_simulate_real_mode_procedure_retf(&r);
    return 0;
}

int main(int argc, char **argv)
{
    unsigned short n = argc > 1 ? (unsigned short)atoi(argv[1]) : 10000;
    _go32_dpmi_seginfo info, dos;
    unsigned long long t0, t1, t2;
    uclock_t u0, u1, u2;
    unsigned lin, i;

    if (!(n > 0)) n = 10000;
    has_tsc = tsc_present();
    info.pm_offset = (unsigned long)handler;
    if (_go32_dpmi_allocate_real_mode_callback_retf(&info, &cb_regs) != 0) {
        printf("RMCB-BENCH no callback (0303h refused)\n");
        return 1;
    }
    dos.size = 4;                       /* 64 bytes */
    if (_go32_dpmi_allocate_dos_memory(&dos) != 0) {
        printf("RMCB-BENCH no DOS memory\n");
        return 1;
    }
    lin = dos.rm_segment * 16u;
    for (i = 0; i < sizeof loop_code; i++)
        _farpokeb(_dos_ds, lin + i, loop_code[i]);
    _farpokeb(_dos_ds, lin + 0x1F, 0xCB);                    /* the null target's RETF */
    /* the null far call first: ptr = seg:001Fh */
    _farpokew(_dos_ds, lin + 0x20, 0x1F), _farpokew(_dos_ds, lin + 0x22, dos.rm_segment);
    run(dos.rm_segment, 100);
    u0 = uclock();
    t0 = tsc();
    run(dos.rm_segment, n);
    t1 = tsc();
    u1 = uclock() - u0;
    /* then the callback: ptr = its real-mode address */
    _farpokew(_dos_ds, lin + 0x20, info.rm_offset), _farpokew(_dos_ds, lin + 0x22, info.rm_segment);
    calls = 0;
    run(dos.rm_segment, 100);
    calls = 0;
    u2 = uclock();
    t2 = tsc();
    run(dos.rm_segment, n);
    t2 = tsc() - t2;
    u2 = uclock() - u2;
    printf("RMCB-BENCH n=%u callback=%lu ns each", n, (unsigned long)(u2 * 1000000000.0 / UCLOCKS_PER_SEC / n));
    if (has_tsc)
        printf(" %lu cycles", (unsigned long)(t2 / n));
    printf(", loop=%lu ns each", (unsigned long)(u1 * 1000000000.0 / UCLOCKS_PER_SEC / n));
    if (has_tsc)
        printf(" %lu cycles", (unsigned long)((t1 - t0) / n));
    printf(", handler calls=%lu\n", calls);
    _go32_dpmi_free_real_mode_callback(&info);
    _go32_dpmi_free_dos_memory(&dos);
    return calls == n ? 0 : 1;
}
