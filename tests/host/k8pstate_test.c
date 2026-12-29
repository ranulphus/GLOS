/* kernel/drv/k8pstate.c against AMD's BKDG for NPT family 0Fh (32559 rev 3.08): the FID/VID tables, the
 * FIDVID_STATUS fields, the recognition algorithm's P[Max]/P[Min], the _PSS control field, an AML _PSS package. */
#include <stdio.h>
#include <string.h>
#include "k8pstate.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("k8pstate_test: FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static u32 put_dw(u8 *b, u32 i, u32 v) { b[i] = 0x0C, b[i + 1] = (u8)v, b[i + 2] = (u8)(v >> 8), b[i + 3] = (u8)(v >> 16), b[i + 4] = (u8)(v >> 24); return i + 5; }
static u32 put_w(u8 *b, u32 i, u32 v) { b[i] = 0x0B, b[i + 1] = (u8)v, b[i + 2] = (u8)(v >> 8); return i + 3; }
static u32 put_b(u8 *b, u32 i, u32 v) { b[i] = 0x0A, b[i + 1] = (u8)v; return i + 2; }

int main(void)
{
    struct k8_fidvid s;
    struct k8_pair pmax, pmin;
    struct k8_pss e[K8_PSS_MAX];
    u8 b[256];
    u32 i, ctl, st, ctl2, st2;
    int n;

    /* Tables 66/67: FID to core MHz */
    CHECK(k8_fid_mhz(0) == 800 && k8_fid_mhz(7) == 1500, "low FIDs: %u %u", k8_fid_mhz(0), k8_fid_mhz(7));
    CHECK(k8_fid_mhz(8) == 1600 && k8_fid_mhz(0x19) == 3300, "high FIDs: %u %u", k8_fid_mhz(8), k8_fid_mhz(0x19));
    /* Table 71: VID to volts (tenths of a mV) */
    CHECK(k8_vid_mv10(0x00) == 15500 && k8_vid_mv10(0x0E) == 12000 && k8_vid_mv10(0x1F) == 7750, "VIDs 0-1F");
    CHECK(k8_vid_mv10(0x20) == 7625 && k8_vid_mv10(0x2E) == 5875 && k8_vid_mv10(0x3F) == 3750, "VIDs 20-3F: %u %u %u",
          k8_vid_mv10(0x20), k8_vid_mv10(0x2E), k8_vid_mv10(0x3F));

    /* FIDVID_STATUS of a 2.6 GHz X2 at full speed: cur 12h/0Ah, start 02h/12h, max 12h/08h, ramp 06h, intermediate */
    k8_fidvid_decode(0x12u | 0x02u << 8 | 0x12u << 16 | 0x06u << 24,
                     0x0Au | 0x12u << 8 | 0x08u << 16 | 1u << 29, &s);
    CHECK(s.cur_fid == 0x12 && s.start_fid == 0x02 && s.max_fid == 0x12 && s.max_ramp_vid == 0x06 && !s.pending,
          "fids %x %x %x ramp %x", s.cur_fid, s.start_fid, s.max_fid, s.max_ramp_vid);
    CHECK(s.cur_vid == 0x0A && s.start_vid == 0x12 && s.max_vid == 0x08 && s.int_pstate && !s.pstate_step,
          "vids %x %x %x int %u", s.cur_vid, s.start_vid, s.max_vid, s.int_pstate);
    k8_fidvid_decode(1u << 31, 1u << 24 | 5u << 25, &s);
    CHECK(s.pending && s.pstate_step && s.alt_vid_offset == 5, "pending/step/altvid");
    /* 10.5.1.1 step 1, the usual case: P[Max] = MaxFID at MaxVID + 2 (50 mV less), P[Min] = the start pair */
    k8_fidvid_decode(0x12u | 0x02u << 8 | 0x12u << 16, 0x0Au | 0x12u << 8 | 0x08u << 16, &s);
    k8_pmax_pmin(&s, &pmax, &pmin);
    CHECK(pmax.fid == 0x12 && pmax.vid == 0x0A && pmin.fid == 0x02 && pmin.vid == 0x12,
          "P[Max] %x/%x P[Min] %x/%x", pmax.fid, pmax.vid, pmin.fid, pmin.vid);
    CHECK(k8_fid_mhz(pmax.fid) == 2600 && k8_vid_mv10(pmax.vid) == 13000 && k8_fid_mhz(pmin.fid) == 1000
          && k8_vid_mv10(pmin.vid) == 11000, "2600 MHz 1.300 V / 1000 MHz 1.100 V");
    /* ... and its special case: MaxFID 2Ah with a MaxVID: P[Max] = start + 1 GHz, P[Min] = 1000 MHz at StartVID */
    k8_fidvid_decode(0x0Cu << 8 | 0x2Au << 16, 0x0Eu << 8 | 0x06u << 16, &s);
    k8_pmax_pmin(&s, &pmax, &pmin);
    CHECK(pmax.fid == 0x16 && pmax.vid == 0x08 && pmin.fid == 0x02 && pmin.vid == 0x0E,
          "special: P[Max] %x/%x P[Min] %x/%x", pmax.fid, pmax.vid, pmin.fid, pmin.vid);

    /* 10.6.2.1: the control field (IRT 80 us, RVO 50 mV, PLL 2 us, MVS 25 mV, VST 100 us, VID 0Ah, FID 12h) */
    ctl = 3u << 30 | 2u << 28 | 2u << 20 | 0u << 18 | 5u << 11 | 0x0Au << 6 | 0x12u;
    st = 0x0Au << 6 | 0x12u;
    /* ... and a VID over 1Fh (25h, 0.6875 V): its bit 5 only in the status field */
    ctl2 = 3u << 30 | 2u << 28 | 2u << 20 | 5u << 11 | (0x25u & 0x1F) << 6 | 0x02u;
    st2 = 0x25u << 6 | 0x02u;
    e[0].control = ctl, e[0].status = st;
    k8_pss_decode(&e[0]);
    CHECK(e[0].fid == 0x12 && e[0].vid == 0x0A && e[0].vst_us == 100 && e[0].mvs_mv == 25 && e[0].pll_us == 2
          && e[0].rvo_mv == 50 && e[0].irt_us == 80 && !e[0].ext, "control: fid %x vid %x vst %u mvs %u pll %u rvo %u irt %u",
          e[0].fid, e[0].vid, e[0].vst_us, e[0].mvs_mv, e[0].pll_us, e[0].rvo_mv, e[0].irt_us);
    e[1].control = ctl2, e[1].status = st2;
    k8_pss_decode(&e[1]);
    CHECK(e[1].vid == 0x25 && e[1].fid == 0x02, "VID bit 5 from the status field: %x", e[1].vid);

    /* An AML Name(_PSS, Package (2) { ... }): DWords, Words, Bytes */
    memcpy(b, "_PSS", 4);
    i = 4;
    b[i++] = 0x12, b[i++] = 0x40 | 0x05, b[i++] = 0x00, b[i++] = 2;     /* (a two-byte PkgLength) */
    b[i++] = 0x12, b[i++] = 0x20, b[i++] = 6;
    i = put_dw(b, i, 2600), i = put_dw(b, i, 89000), i = put_b(b, i, 100), i = put_b(b, i, 7);
    i = put_dw(b, i, ctl), i = put_dw(b, i, st);
    b[i++] = 0x12, b[i++] = 0x20, b[i++] = 6;
    i = put_w(b, i, 1000), i = put_w(b, i, 32000), i = put_b(b, i, 100), i = put_b(b, i, 7);
    i = put_dw(b, i, ctl2), i = put_dw(b, i, st2);
    n = k8_aml_pss(b, i, e, K8_PSS_MAX);
    CHECK(n == 2, "parsed %d entries", n);
    CHECK(n == 2 && e[0].mhz == 2600 && e[0].mw == 89000 && e[0].lat_us == 100 && e[0].bm_us == 7 && e[0].fid == 0x12
          && e[1].mhz == 1000 && e[1].mw == 32000 && e[1].vid == 0x25, "entries: %u/%u %u/%u", e[0].mhz, e[0].mw,
          e[1].mhz, e[1].mw);
    CHECK(k8_aml_pss(b, i - 3, e, K8_PSS_MAX) == 0, "cut short: none");
    CHECK(k8_aml_pss(b, i, e, 1) == 1, "kept to max");
    b[4] = 0x08;                                /* (a Method's flags byte, not a package: not read without AML) */
    CHECK(k8_aml_pss(b, i, e, K8_PSS_MAX) == 0, "a method: none");

    /* 10.5.7.2's planner. AMD's figure 9: 800 MHz at 1.45 V (FID 0, VID 4) to 2000 MHz at 1.50 V (FID 0Ch, VID 2),
       RVO 50 mV, MVS 25 mV, VST 100 us: VID 4 to 0 by 25 mV, FID 0 to 0Ah (1800, the portal) to 0Ch, VID to 2 */
    {
        struct k8_timing tm = { 100, 25, 50, 80, 2 };
        struct k8_step st[K8_PLAN_MAX];
        static const u8 want9[][3] = { { 1, 0, 3 }, { 1, 0, 2 }, { 1, 0, 1 }, { 1, 0, 0 }, { 2, 0x0A, 0 }, { 2, 0x0C, 0 },
                                       { 1, 0x0C, 2 } };
        static const u8 down[][3] = { { 1, 0x12, 8 }, { 1, 0x12, 7 }, { 2, 0x10, 7 }, { 2, 0x0E, 7 }, { 2, 0x02, 7 },
                                      { 1, 0x02, 0x12 } };
        static const u8 upw[][3] = { { 1, 2, 0x11 }, { 1, 2, 0x10 }, { 1, 2, 0x0F }, { 1, 2, 0x0E }, { 1, 2, 0x0D },
                                     { 1, 2, 0x0C }, { 1, 2, 0x0B }, { 1, 2, 0x0A }, { 1, 2, 9 }, { 1, 2, 8 },
                                     { 1, 2, 7 }, { 2, 0x0E, 7 }, { 2, 0x10, 7 }, { 2, 0x12, 7 }, { 1, 0x12, 9 } };
        int k, ok;
        n = k8_plan(0, 4, 0x0C, 2, 0, 0, &tm, st, K8_PLAN_MAX);
        ok = n == 7;
        for (k = 0; ok && k < n; k++)
            ok = st[k].kind == want9[k][0] && st[k].fid == want9[k][1] && st[k].vid == want9[k][2]
                 && st[k].wait_us == (st[k].kind == K8_STEP_VID ? 100 : 80);
        CHECK(ok, "figure 9: %d steps", n);
        for (k = 0; k < n && !ok; k++)
            printf("  step %d: kind %u fid %x vid %x wait %u\n", k, st[k].kind, st[k].fid, st[k].vid, st[k].wait_us);
        /* bench H (12-29's survey): the BIOS's 2600 MHz at 1.325 V (12h/09h) down to P[Min] 1000 MHz at 1.100 V
           (02h/12h); MaxVID 07h = MaxRampVID: the RVO's 50 mV above the current, VID 9 to 7, FID 12h to 10h to 0Eh
           (2200, in 1000 MHz's portal) to 02h, VID to 12h */
        n = k8_plan(0x12, 9, 0x02, 0x12, 7, 7, &tm, st, K8_PLAN_MAX);
        ok = n == 6;
        for (k = 0; ok && k < n; k++)
            ok = st[k].kind == down[k][0] && st[k].fid == down[k][1] && st[k].vid == down[k][2];
        CHECK(ok, "bench H down: %d steps", n);
        for (k = 0; k < n && !ok; k++)
            printf("  step %d: kind %u fid %x vid %x\n", k, st[k].kind, st[k].fid, st[k].vid);
        /* ... and back: VID 12h to 7 (the final's 9 less the RVO) a code at a time, FID 2 to 0Eh (the portal's
           highest) to 10h to 12h, VID to 9 */
        n = k8_plan(0x02, 0x12, 0x12, 9, 7, 7, &tm, st, K8_PLAN_MAX);
        ok = n == 15;
        for (k = 0; ok && k < n; k++)
            ok = st[k].kind == upw[k][0] && st[k].fid == upw[k][1] && st[k].vid == upw[k][2];
        CHECK(ok, "bench H up: %d steps", n);
        for (k = 0; k < n && !ok; k++)
            printf("  step %d: kind %u fid %x vid %x\n", k, st[k].kind, st[k].fid, st[k].vid);
        /* refusals: a final VID above MaxVID's voltage, the current one above MaxRampVID's, too few steps allowed */
        CHECK(k8_plan(0x12, 9, 0x02, 6, 7, 7, &tm, st, K8_PLAN_MAX) < 0, "final VID past MaxVID refused");
        CHECK(k8_plan(0x12, 6, 0x02, 0x12, 7, 7, &tm, st, K8_PLAN_MAX) < 0, "current VID past MaxRampVID refused");
        CHECK(k8_plan(0x02, 0x12, 0x12, 9, 7, 7, &tm, st, 10) < 0, "more steps than room: refused");
        /* an odd FID (revision G): 2700 MHz (13h) down to 1000 MHz: to 12h first */
        n = k8_plan(0x13, 9, 0x02, 0x12, 7, 7, &tm, st, K8_PLAN_MAX);
        CHECK(n > 0 && st[2].kind == K8_STEP_FID && st[2].fid == 0x12, "odd FID: first to 12h (%d, %x)", n, st[2].fid);
        /* already there: no steps */
        CHECK(k8_plan(0x12, 9, 0x12, 9, 7, 7, &tm, st, K8_PLAN_MAX) == 0, "no change: none");
        /* VCO arithmetic */
        CHECK(k8_vco_mhz(0) == 1600 && k8_vco_mhz(2) == 2000 && k8_vco_mhz(8) == 1600 && k8_vco_mhz(0x12) == 2600, "vco");
    }

    printf("k8pstate_test: %d failures\n", fails);
    return fails != 0;
}
