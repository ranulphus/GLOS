/* SSETEST: SSE under GLOS (2026-12-11). Every DPMI program's SSE instruction was a SIGILL on a Pentium III or
   later until GLOS set CR4.OSFXSR and saved the FPU with FXSAVE (kernel/arch/cpu.c, kernel/dpmi/host.c): Quake 3's
   QVM compiler, found by DOS-Ports on p4cuda. Its lines, one a fact:

     SSETEST                the probe: "SSETEST cpu fxsr=F sse=S sse2=T", then each instruction tried with SIGILL
                            caught: "SSETEST xorps=ok|SIGILL", "cvttss2si=ok|SIGILL|bad", "paddq=ok|SIGILL"
                            (SSE2), "mxcsr=1f80" (as a new program finds it); exit 0 if every one the CPU names works
     SSETEST KEEP N SEED    N rounds, each: XMM0-7, MXCSR and the x87's control word loaded with SEED's values, a
                            stretch of about a quarter second with DOS calls (other threads, other machines run),
                            then all of them read back: "SSETEST keep ok rounds=N seed=SEED sse=S", or "SSETEST keep
                            BAD round=R what=..." and exit 1. Two at once with different seeds, each in a machine of
                            its own, prove the switch keeps each one's registers.
     SSETEST XM             an unmasked SIMD exception (DIVPS by zero with MXCSR's ZM clear): a #XM (vector 19),
                            the program's end (DJGPP hooks no exception 19: GLOS's crash report), or "SSETEST xm
                            SIGFPE" if its library takes it; never "SSETEST xm survived".

   Built by DJGPP for a 386: no compiled code uses an XMM register, so between the asm statements below only
   another thread's switch could change one. */
#include <dpmi.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static jmp_buf back;
static volatile int sig_seen;

static void on_sig(int s)
{
    sig_seen = s;
    longjmp(back, 1);
}

static void cpuid1(unsigned *edx)
{
    unsigned a = 1, b, c, d;
    __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d));
    *edx = d;
}

static int has_cpuid(void)
{
    unsigned f0, f1;
    __asm__ volatile("pushfl; popl %0; movl %0, %1; xorl $0x200000, %0; pushl %0; popfl; pushfl; popl %0;"
                     "pushl %1; popfl" : "=&r"(f0), "=&r"(f1));
    return ((f0 ^ f1) & 0x200000) != 0;
}

/* One instruction tried: 0 it ran, 1 SIGILL. */
#define TRY(name, body) do {                                                    \
        sig_seen = 0;                                                           \
        if (!setjmp(back)) { body; printf("SSETEST %s=ok\n", name); }           \
        else { printf("SSETEST %s=SIGILL\n", name); bad++; }                    \
    } while (0)

static int probe(void)
{
    unsigned edx = 0;
    int fxsr, sse, sse2;
    volatile int bad = 0;                       /* (across the longjmps) */
    if (has_cpuid())
        cpuid1(&edx);
    fxsr = (edx >> 24) & 1, sse = (edx >> 25) & 1, sse2 = (edx >> 26) & 1;
    printf("SSETEST cpu fxsr=%d sse=%d sse2=%d\n", fxsr, sse, sse2);
    signal(SIGILL, on_sig);
    if (sse) {
        static float one = 3.75f;
        volatile int r = 0;
        volatile unsigned m = 0;
        sig_seen = 0;                           /* (first: before any SSE arithmetic sets a flag in it, as */
        if (!setjmp(back)) {                    /* CVTTSS2SI's inexact 3.75 sets PE, bit 5) */
            __asm__ volatile("stmxcsr %0" : "=m"(m));
            printf("SSETEST mxcsr=%04x\n", m);
            bad += m != 0x1F80;
        } else {
            printf("SSETEST mxcsr=SIGILL\n");
            bad++;
        }
        TRY("xorps", __asm__ volatile("xorps %%xmm0, %%xmm0" ::: "memory"));
        sig_seen = 0;
        if (!setjmp(back)) {
            __asm__ volatile("cvttss2si %1, %0" : "=r"(r) : "m"(one));
            printf("SSETEST cvttss2si=%s\n", r == 3 ? "ok" : "bad");
            bad += r != 3;
        } else {
            printf("SSETEST cvttss2si=SIGILL\n");
            bad++;
        }
    }
    if (sse2)
        TRY("paddq", __asm__ volatile("paddq %%xmm1, %%xmm1" ::: "memory"));
    signal(SIGILL, SIG_DFL);
    printf("SSETEST probe %s\n", bad ? "BAD" : "ok");
    return bad ? 1 : 0;
}

/* The values of a seed: 32 dwords for XMM0-7, MXCSR's rounding (bits 13-14) and FZ, the x87's rounding and
   precision. Each seed's differ from every other's in every register. */
static void seeded(unsigned seed, unsigned v[32], unsigned *mxcsr, unsigned short *fcw)
{
    unsigned i;
    for (i = 0; i < 32; i++)
        v[i] = (seed * 0x9E3779B1u) ^ (i * 0x01000193u) ^ 0x5A5A0000u;
    *mxcsr = 0x1F80 | ((seed & 3) << 13) | ((seed & 4) ? 0x8000 : 0);
    *fcw = (unsigned short)(0x007F | ((seed & 3) << 10) | (((seed >> 2) & 3) << 8));
}

static void xmm_load(const unsigned v[32])
{
    __asm__ volatile("movups 0(%0), %%xmm0; movups 16(%0), %%xmm1; movups 32(%0), %%xmm2; movups 48(%0), %%xmm3;"
                     "movups 64(%0), %%xmm4; movups 80(%0), %%xmm5; movups 96(%0), %%xmm6; movups 112(%0), %%xmm7"
                     :: "r"(v) : "memory");
}

static void xmm_store(unsigned v[32])
{
    __asm__ volatile("movups %%xmm0, 0(%0); movups %%xmm1, 16(%0); movups %%xmm2, 32(%0); movups %%xmm3, 48(%0);"
                     "movups %%xmm4, 64(%0); movups %%xmm5, 80(%0); movups %%xmm6, 96(%0); movups %%xmm7, 112(%0)"
                     :: "r"(v) : "memory");
}

/* About a quarter second of integer work and DOS calls: the scheduler's quanta are 20 ms, so other threads and
   machines run in it many times. */
static void stretch(void)
{
    clock_t end = clock() + CLOCKS_PER_SEC / 4;
    volatile unsigned x = 1;
    __dpmi_regs r;
    while (clock() < end) {
        unsigned i;
        for (i = 0; i < 20000; i++)
            x = x * 1103515245u + 12345u;
        memset(&r, 0, sizeof r);
        r.h.ah = 0x0B;                          /* (DOS: input waiting? A call through the host each time) */
        __dpmi_int(0x21, &r);
    }
}

static int keep(int rounds, unsigned seed)
{
    unsigned edx = 0, want[32], got[32], mx, mx_got = 0;
    unsigned short fcw, fcw_got = 0;
    int sse, r;
    if (has_cpuid())
        cpuid1(&edx);
    sse = (edx >> 25) & 1;
    seeded(seed, want, &mx, &fcw);
    for (r = 0; r < rounds; r++) {
        want[0] ^= (unsigned)r;                 /* (each round's values new) */
        __asm__ volatile("fldcw %0" :: "m"(fcw));
        if (sse) {
            xmm_load(want);
            __asm__ volatile("ldmxcsr %0" :: "m"(mx));
        }
        stretch();
        __asm__ volatile("fnstcw %0" : "=m"(fcw_got));
        if (sse) {
            xmm_store(got);
            __asm__ volatile("stmxcsr %0" : "=m"(mx_got));
        }
        __asm__ volatile("fldcw %0" :: "m"((unsigned short){0x037F}));
        if (sse)
            __asm__ volatile("ldmxcsr %0" :: "m"((unsigned){0x1F80}));
        if (fcw_got != fcw) {
            printf("SSETEST keep BAD round=%d what=fcw want=%04x got=%04x\n", r, fcw, fcw_got);
            return 1;
        }
        if (sse && mx_got != mx) {
            printf("SSETEST keep BAD round=%d what=mxcsr want=%04x got=%04x\n", r, mx, mx_got);
            return 1;
        }
        if (sse && memcmp(want, got, sizeof want) != 0) {
            int i = 0;
            while (want[i] == got[i])
                i++;
            printf("SSETEST keep BAD round=%d what=xmm%d want=%08x got=%08x\n", r, i / 4, want[i], got[i]);
            return 1;
        }
    }
    printf("SSETEST keep ok rounds=%d seed=%u sse=%d\n", rounds, seed, sse);
    return 0;
}

static int xm(void)
{
    static const float one[4] = { 1, 1, 1, 1 }, zero[4] = { 0, 0, 0, 0 };
    unsigned edx = 0, m = 0x1F80 & ~0x0200u;    /* (ZM, bit 9, clear: a divide by zero raises) */
    if (has_cpuid())
        cpuid1(&edx);
    if (!((edx >> 25) & 1)) {
        printf("SSETEST xm nosse\n");
        return 0;
    }
    signal(SIGFPE, on_sig);
    printf("SSETEST xm start\n");
    fflush(stdout);
    if (!setjmp(back)) {
        __asm__ volatile("ldmxcsr %2; movups %0, %%xmm0; divps %1, %%xmm0" :: "m"(one), "m"(zero), "m"(m) : "memory");
        printf("SSETEST xm survived\n");
        return 1;
    }
    printf("SSETEST xm SIGFPE\n");
    return 0;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc >= 2 && !strcmp(argv[1], "KEEP"))
        return keep(argc >= 3 ? atoi(argv[2]) : 8, argc >= 4 ? (unsigned)atoi(argv[3]) : 1);
    if (argc >= 2 && !strcmp(argv[1], "XM"))
        return xm();
    return probe();
}
