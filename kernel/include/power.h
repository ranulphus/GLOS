/* The CPU's power management as GLOS finds it (kernel/drv/power.c): the survey before C1E and ACPI's C-states. */
#ifndef K_POWER_H
#define K_POWER_H
#include "types.h"
#include "io.h"
#include "k8pstate.h"

#define POWER_OTHER 0
#define POWER_INTEL 1
#define POWER_AMD   2

#define POWER_C1E_NONE   0              /* the CPU has none */
#define POWER_C1E_ON     1
#define POWER_C1E_OFF    2
#define POWER_C1E_BIOS   3              /* the BIOS's to set, nothing GLOS can read (Prescott, Pentium D) */
#define POWER_C1E_UNREAD 4              /* its MSR wouldn't read (#GP) */

#define POWER_TABLES 24

struct power_info {
    /* the CPU */
    u8 cpu_known, vendor, mwait, tsc_invariant, c1e, c1e_smi, has_tsc;
    u32 tsc_q16;                        /* the TSC's cycles per PM timer tick, times 65536 (0: not measured) */
    u32 family, model, stepping, mwait_states, c1e_msr;
    /* ACPI */
    u32 rsdp, rsdt;
    u8 acpi_rev, fadt, sci_en, pm_tmr_ticks, s5, slp_typ_a, slp_typ_b;
    char oem[7];
    char tables[POWER_TABLES][4];
    u32 ntables;
    u32 sci, smi_cmd, acpi_enable, pm1a_evt, pm1a_cnt, pm1b_cnt, pm2_cnt, pm_tmr, flags;
    u32 p_lvl2_lat, p_lvl3_lat;
    u32 p_blk, p_blk_len, cpus_aml, madt_cpus;
    /* AMD family 0Fh P-states, read only (the owner's Cool'n'Quiet plan, 2026-12-29, step 1): CPUID 8000_0007h's
       EDX, FIDVID_STATUS (read: k8_fidvid 1), the BIOS's _PSS (the first plain package; methods counted, not read
       without AML) and the PowerNow! PSB's place in F0000h-FFFFFh */
    u32 apm_edx, fidvid_lo, fidvid_hi, pss_at[4], psb_at;
    u8 k8, k8_fidvid, pss_cands, pss_n, pss_methods, pss_named, psb_ver;
    struct k8_pss pss[K8_PSS_MAX];
};

void power_survey(void);                        /* once, at the start: a GLOS-POWER line */
const struct power_info *power_get(void);
u32 power_text(char *b, u32 room);              /* glos power */
const char *power_c1e_word(int c);
const char *power_c2_word(const struct power_info *p);
const char *power_c3_word(const struct power_info *p);

/* (step 3, the owner's 2026-12-21: in the BIOS's own mode, SCI_EN as it found it) */
int power_can_off(void);                        /* \_S5 found, and a PM1a_CNT to write it to */
void power_flush(const char *why);              /* before the power goes or a reset: the volumes' held writes and
                                                   the IDE disks' caches out (GLOS-END flush) */
void power_off(void);                           /* vm_leave's end: S5, interrupts off; returns only if the PC is
                                                   still on a second later */
extern u16 power_c2_port;                       /* [power] idle = c2 and C2 there: P_LVL2's port, else 0 */
extern u32 power_c2_entries;
void power_idle_c2(void);
extern u16 power_c3_port;                       /* [power] idle = c3 and C3 there: P_LVL3's port, else 0 */
extern u32 power_c3_entries, power_c3_demoted, power_c3_waived;
void power_idle_c3(void);                       /* ... C3 while no DOS program runs and no bus master was busy */
void power_config(void);                        /* [power] idle, once GLOS.CFG is read (config.c) */

/* (the owner's 2026-12-24, "PM timer as GLOS's clock") The kernel's TSC: the CPU's own plus what idles that stop it
   (C3, C1E) lost, by ACPI's PM timer (power_deep_enter/leave around such an idle). The kernel's measures of time by
   the TSC (vjoy's rate, machines' PIT between ticks, MIDI's microseconds) read this one; a DOS program's own RDTSC
   is the CPU's, so those idles are for when no DOS program runs (power_deep_allowed, the owner's choice). */
extern volatile u64 power_tsc_adj;
static inline u64 ktsc(void) { return rdtsc() + power_tsc_adj; }
void power_deep_enter(void);                    /* interrupts off: the PM timer and the TSC read together */
void power_deep_leave(void);                    /* ... and again: the TSC moved on by what it missed */
int power_deep_allowed(const char **why);       /* a TSC-stopping idle now: 1, or 0 and why ("program", "machine") */
int power_pm_wait_us(u32 us);                   /* a wait by the PM timer (P-states' VST/IRT); 0: no timer */
void power_deep_tick(void);                     /* a deep time's PM ticks summed (at least every 4.68 s) */
extern u32 power_deep_measured, power_deep_lost_n;
extern u64 power_deep_lost;                       /* the idle thread's, interrupts off: C2, then HLT */

#endif
