/* Hardware monitors and the CPUs' own thermal readouts, decoded (kernel/drv/hwmchip.c): which chip answers at an
 * SMBus address or behind a Super-I/O, by its maker's and its chip's ID registers; what its temperature registers
 * mean; and what a CPU's thermal registers say. Plain C over a register-reading function and the values read, so
 * that tests/host/hwmon_test.c runs it with the data sheets' values; kernel/drv/hwmon.c does the reading (the
 * SMBus's transfers, the Super-I/O's ports, the MSRs and PCI's registers) and the writing of the lines.
 *
 * Nothing here writes: a chip is told by reads alone, and one whose IDs match no chip below is left alone. */
#ifndef K_DRV_HWMCHIP_H
#define K_DRV_HWMCHIP_H

#include "types.h"

#define HWM_NONE    (-999999)           /* a temperature not read (no sensor there, or it didn't answer) */
#define HWM_TEMPS   3                   /* a chip's temperatures, at most */

/* A chip's register read: its byte, or -1 (no answer). addr: an SMBus address, or 0 for a monitor read through
   its own ports (a Super-I/O's); reg: bank << 8 | register (a bank other than 0 only through its own ports). */
typedef int (*hwm_rd)(void *ctx, u8 addr, u16 reg);

/* The chips' families: how their temperatures are read. */
#define HWF_WINBOND 1                   /* Winbond W8378x/W83627 and Asus's AS99127F: temp1 at 27h, the others in
                                           banks 1 and 2 (50h, 51h) or, over the SMBus, LM75-like sub-addresses */
#define HWF_LM78    2                   /* National LM78/LM79: one, at 27h */
#define HWF_GL518   3                   /* Genesys GL518SM/GL520SM: one, at 04h, 119 (130) above 0 C */
#define HWF_ID3E    4                   /* chips with a company ID at 3Eh: LM85 class, LM87, ADM9240, DS1780 */
#define HWF_LM90    5                   /* LM90 class (LM86, LM90, LM99, ADM1032, ADT7461): local and remote */
#define HWF_IT87    6                   /* ITE IT87xx: three, at 29h-2Bh */

struct hwm_chip {
    const char *name;                   /* short, small letters: "w83781d" (the Devices page's ID too) */
    const char *full;                   /* its maker's and its name: "Winbond W83781D" */
    u8 family, ntemp;
    u8 reg[HWM_TEMPS];                  /* (ID3E, LM78, IT87, GL518: each temperature's register) */
    const char *label[HWM_TEMPS];       /* each temperature's name, the data sheet's */
    u8 ldn;                             /* (a Super-I/O's) its monitor's logical device */
    u8 key;                             /* (a Super-I/O's) its configuration key: HWK_WINBOND, HWK_ITE */
};

#define HWK_WINBOND 1                   /* 87h 87h to the index port; out with AAh */
#define HWK_ITE     2                   /* 87h 01h 55h 55h (AAh at 4Eh); out with 02h to register 02h */

/* The chip at an SMBus address of 2Ch-2Fh, or 0. Its registers read through rd (bank 0's, byte by byte); *why, if
   not 0, says what was there when it was nothing known ("no answer", "unknown"). */
const struct hwm_chip *hwm_smbus_chip(hwm_rd rd, void *ctx, u8 addr, const char **why);
/* ... of 4Ch-4Dh: an LM90-class sensor, or 0. */
const struct hwm_chip *hwm_smbus_lm90(hwm_rd rd, void *ctx, u8 addr, const char **why);
/* A Winbond's LM75-like sub-addresses over the SMBus (its register 4Ah): how many, each in sub[] (its temp2's, then
   its temp3's; 0 for one switched off). */
u32 hwm_winbond_subs(const struct hwm_chip *c, int reg4a, u8 sub[2]);

/* A Super-I/O's chip by its ID registers (20h, 21h), as the key `key` opened it; 0 if none known (its monitor then
   untouched). */
const struct hwm_chip *hwm_sio_chip(int key, int id20, int id21);
/* A Super-I/O's monitor, through its own ports: 1 if its vendor ID is its maker's (read, never written). */
int hwm_it87_typed(const struct hwm_chip *c);
int hwm_isa_confirm(const struct hwm_chip *c, hwm_rd rd, void *ctx);

/* The chip's temperatures now, in thousandths of a degree C (HWM_NONE: not read). addr: its SMBus address, or 0
   through its own ports. The number of them. */
u32 hwm_chip_temps(const struct hwm_chip *c, hwm_rd rd, void *ctx, u8 addr, s32 t[HWM_TEMPS]);
/* An LM75-like temperature register's first byte (whole degrees, two's complement), as thousandths. */
s32 hwm_lm75_mdeg(int msb);

/* ---- the CPU's own */

/* What CPUID said (hwmon.c asks it). */
struct hwm_cpuid {
    u32 has;                            /* 0: no CPUID (a 486 or older) */
    u32 vendor;                         /* HWV_* */
    u32 family, model, stepping;        /* with the extended family and model, as the makers say to add them */
    u32 max, max_ext;                   /* the largest basic and extended leaves */
    u32 edx1, ecx1;                     /* leaf 1's features */
    u32 eax6;                           /* leaf 6's EAX (0 where there is none) */
    u32 edx_8007, ecx_8008;             /* 8000_0007h's EDX, 8000_0008h's ECX (AMD's) */
};

#define HWV_OTHER 0
#define HWV_INTEL 1
#define HWV_AMD   2

/* What can be read: */
#define HWC_NONE  0                     /* nothing (why: hwm_cpu_plan's) */
#define HWC_DTS   1                     /* Intel's digital readout: MSR 19Ch's degrees below TjMax */
#define HWC_TM    2                     /* Intel's thermal monitor's state alone (MSR 19Ch bits 0-1): no figure */
#define HWC_K8    3                     /* AMD's family 0Fh, revision F or G: F3xE4's CurTmp */

struct hwm_cpu_plan {
    u32 kind;                           /* HWC_* */
    u32 tjmax;                          /* (DTS) TjMax by the model, 0 if MSR 1A2h is to be read */
    u32 rev;                            /* (K8) 'F' or 'G' */
    u32 cores;                          /* (K8) cores whose sensor F3xE4 selects */
    u32 misc_enable;                    /* 1 if MSR 1A0h may be read (TM1's enable: a Pentium 4, a Pentium M, later) */
    const char *name;                   /* the CPU, short: "Pentium 4", "Athlon 64" */
    const char *why;                    /* (NONE) why not */
};

void hwm_cpu_plan(const struct hwm_cpuid *id, struct hwm_cpu_plan *p);
/* MSR 19Ch's low half as a temperature (DTS): tjmax minus its readout (bits 22:16), in thousandths; *valid its bit 31. */
s32 hwm_dts_mdeg(u32 therm_status, u32 tjmax, int *valid);
/* MSR 1A2h's low half: TjMax (bits 23:16), or 0 if it says nothing usable. */
u32 hwm_tjmax_target(u32 temp_target);
/* MSR 19Ch's thermal monitor bits as words: "ok", "hot now", "was hot". */
const char *hwm_tm_state(u32 therm_status);
/* F3xE4 as CurTmp - 49 in thousandths, by the revision ('F': bits 23:16, whole degrees; 'G': bits 23:14, quarters);
   *tcontrol (if not 0) minus TjOffset * 2 (bits 28:24), never below 0, as the BKDG's Tcontrol. */
s32 hwm_k8_mdeg(u32 e4, u32 rev, s32 *tcontrol);
/* F3xE4's low byte with core n's sensor 0 selected (ThermSenseCoreSel, bit 2: on revisions F and G, 1 is CPU0's;
   ThermSenseSel, bit 6, 0), from the register as it is; bit 31 (SwThermtp) never set. */
u32 hwm_k8_select(u32 e4, u32 core);

/* Thousandths of a degree as text: "47", "-5", "31.25", "45.5" (two decimals at most, rounded); its length. */
u32 hwm_fmt(char *b, u32 room, s32 mdeg);

#endif
