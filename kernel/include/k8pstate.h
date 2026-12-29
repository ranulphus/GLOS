/* AMD family 0Fh (K8, NPT revisions F and G) P-states, read only: what the CPU's FID/VID registers and the BIOS's
 * _PSS say (kernel/drv/k8pstate.c; AMD's BKDG for NPT family 0Fh, publication 32559 rev 3.08, sections 10.5-10.6
 * and 14.2.9). Pure arithmetic and parsing, no I/O: power.c reads the registers and the tables, host tests check
 * this against the BKDG's tables (tests/host/k8pstate_test.c). The owner's plan, 2026-12-29: "Cool'n'Quiet plan for
 * bench H", step 1 (the read-only survey). */
#ifndef K_K8PSTATE_H
#define K_K8PSTATE_H
#include "types.h"

#define K8_MSR_FIDVID_CTL 0xC0010041u
#define K8_MSR_FIDVID_STATUS 0xC0010042u
#define K8_PSS_MAX 8                            /* _PSS entries kept */

/* FIDVID_STATUS (MSR C001_0042h, BKDG 14.2.9.2), decoded */
struct k8_fidvid {
    u8 cur_fid, start_fid, max_fid, max_ramp_vid, pending;
    u8 cur_vid, start_vid, max_vid, pstate_step, alt_vid_offset, int_pstate;
};
void k8_fidvid_decode(u32 lo, u32 hi, struct k8_fidvid *s);

u32 k8_fid_mhz(u32 fid);                        /* tables 66 and 67: 800 MHz + 100 MHz a FID step */
u32 k8_vid_mv10(u32 vid);                       /* table 71: the VID code's voltage in tenths of a millivolt */

/* AMD's P-state recognition algorithm (10.5.1.1), its first step: P[Max] and P[Min], as FID and VID codes. */
struct k8_pair { u8 fid, vid; };
void k8_pmax_pmin(const struct k8_fidvid *s, struct k8_pair *pmax, struct k8_pair *pmin);

/* A _PSS entry: its six DWords (CoreFreq MHz, Power mW, TransitionLatency us, BusMasterLatency us, Control,
   Status) and its control field decoded (10.6.2.1; the VID's bit 5 from the status field, 10.6.2.2) */
struct k8_pss {
    u32 mhz, mw, lat_us, bm_us, control, status;
    u8 fid, vid, ext;
    u16 vst_us, mvs_mv, pll_us, rvo_mv, irt_us;
};
void k8_pss_decode(struct k8_pss *e);

/* An AML Name(_PSS, Package () { Package () { six integers }, ... }) at p, p[0..3] = "_PSS" with n bytes there
   (p[4] on): its entries into out (at most max), the count back; 0 if it isn't such a package of six-integer
   packages. Integers: ZeroOp, OneOp, OnesOp, BytePrefix, WordPrefix, DWordPrefix. */
int k8_aml_pss(const u8 *p, u32 n, struct k8_pss *out, int max);
#endif
