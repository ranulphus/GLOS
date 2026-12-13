/* The CPU's performance counters, over SSH (kernel/arch/pmc.c: glos pmc). Each returns 0, or why not. */
#ifndef K_PMC_H
#define K_PMC_H
#include "types.h"

const char *pmc_start(u32 cpuid_edx, u32 ev0, u32 ev1, int os);
const char *pmc_read(u32 cpuid_edx, char *out, u32 room);      /* the line: GLOS-PMC ev0=.. c0=.. ev1=.. c1=.. */
const char *pmc_stop(u32 cpuid_edx);

/* glos pmc prof (a diagnostic, branch prof-diag, 2026-12-04: P1's 4% of a busy program's time in the kernel): the
   TSC's cycles in trap_dispatch by vector and by where the trap came from, and in the clock tick's parts. Off, it
   costs a flag's test. */
extern volatile u32 prof_on;
u64 prof_tsc(void);
void prof_vec_add(u32 origin, u32 vec, u64 cycles);    /* origin: 0 the kernel, 1 V86, 2 protected-mode user */
void prof_slot_add(u32 slot, u64 cycles);
void prof_port_add(u32 port, int out, u64 cycles);
void prof_int_add(u32 vec, u32 ah, u64 cycles);        /* a machine's service call answered by GLOS, by vector and AH */     /* a machine's port I/O, by port (0-3FFh; above: 400h) and way */
const char *prof_ctl(u32 cpuid_edx, int on);
u32 prof_dump(char *out, u32 room, u32 *at);            /* the next line from *at (0 to start); 0 when done */
enum { PS_CMOS, PS_STICK, PS_SWATCH, PS_HOOK, PS_RTC, PS_VKBC, PS_INT15, PS_JOY, PS_AGENT, PS_MIDI, PS_MIXER,
       PS_SOFTFM, PS_LINES, PS_APP, PS_KICK, PS_WDOG, PS_UENTRY, PS_EOI, PS_PUMP, PS_TEXIT, PS_BACK, PS_ESPFIX, PS_DR_KILLWIN, PS_DR_APP,
       PS_DR_FORCE, PS_DR_WORK, PS_DR_GDB, PS_DR_PIC, PS_DR_TAIL, PS_GP0, PS_IRQ0 = PS_GP0 + 13,
       PS_N = PS_IRQ0 + 16 };
#define PROF(slot, call) do { if (prof_on) { u64 t_ = prof_tsc(); call; prof_slot_add(slot, prof_tsc() - t_); } \
                              else { call; } } while (0)

#endif
