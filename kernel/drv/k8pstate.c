/* AMD family 0Fh P-states, read only: the registers' and the BIOS's tables' meaning (kernel/include/k8pstate.h).
 * Every number here is AMD's BKDG for NPT family 0Fh (32559 rev 3.08): no I/O, no MSR writes. */
#include "k8pstate.h"

#define F(v, at, w) ((u8)(((v) >> (at)) & ((1u << (w)) - 1)))

void k8_fidvid_decode(u32 lo, u32 hi, struct k8_fidvid *s)
{
    s->cur_fid = F(lo, 0, 6);
    s->start_fid = F(lo, 8, 6);
    s->max_fid = F(lo, 16, 6);
    s->max_ramp_vid = F(lo, 24, 6);
    s->pending = F(lo, 31, 1);
    s->cur_vid = F(hi, 0, 6);                   /* (bits 37-32) */
    s->start_vid = F(hi, 8, 6);                 /* (45-40) */
    s->max_vid = F(hi, 16, 6);                  /* (53-48) */
    s->pstate_step = F(hi, 24, 1);              /* (56) */
    s->alt_vid_offset = F(hi, 25, 3);           /* (59-57) */
    s->int_pstate = F(hi, 29, 1);               /* (61) */
}

u32 k8_fid_mhz(u32 fid)
{
    return 800 + 100 * fid;                     /* (table 66: FID 0 800 MHz to 7 1500; table 67: 8 1600 on) */
}

u32 k8_vid_mv10(u32 vid)
{
    vid &= 0x3F;
    return vid < 32 ? 15500 - 250 * vid : 7625 - 125 * (vid - 32);    /* 1.550 V by 25 mV; 0.7625 V by 12.5 mV */
}

void k8_pmax_pmin(const struct k8_fidvid *s, struct k8_pair *pmax, struct k8_pair *pmin)
{
    /* (A higher VID code is a lower voltage: MaxVID + 2 is the maximum voltage less 50 mV.) */
    if (s->max_fid == 0x2A && s->max_vid != 0) {
        pmax->fid = (u8)(s->start_fid + 0x0A), pmax->vid = (u8)(s->max_vid + 2);    /* (start + 1 GHz) */
        pmin->fid = 0x02, pmin->vid = s->start_vid;                                    /* (1000 MHz) */
    } else {
        pmax->fid = s->max_fid, pmax->vid = (u8)(s->max_vid + 2);
        pmin->fid = s->start_fid, pmin->vid = s->start_vid;
    }
}

void k8_pss_decode(struct k8_pss *e)
{
    static const u16 mvs[4] = { 25, 50, 100, 200 }, rvo[4] = { 0, 25, 50, 75 }, irt[4] = { 10, 20, 40, 80 };
    u32 c = e->control;
    e->fid = F(c, 0, 6);
    e->vid = (u8)(F(c, 6, 5) | (F(e->status, 6, 6) & 0x20));     /* (NewVID[5] from the status field's CurrVID[5]) */
    e->vst_us = (u16)(F(c, 11, 7) * 20);
    e->mvs_mv = mvs[F(c, 18, 2)];
    e->pll_us = F(c, 20, 7);
    e->ext = F(c, 27, 1);
    e->rvo_mv = rvo[F(c, 28, 2)];
    e->irt_us = irt[F(c, 30, 2)];
}

/* An AML integer at p[*i] (at most n bytes there): its value, 0 = not an integer this reads. */
static int aml_int(const u8 *p, u32 n, u32 *i, u32 *v)
{
    u32 k = *i, w;
    if (k >= n)
        return 0;
    switch (p[k]) {
    case 0x00: *v = 0, *i = k + 1; return 1;               /* ZeroOp */
    case 0x01: *v = 1, *i = k + 1; return 1;               /* OneOp */
    case 0xFF: *v = 0xFFFFFFFFu, *i = k + 1; return 1;     /* OnesOp */
    case 0x0A: w = 1; break;                               /* BytePrefix */
    case 0x0B: w = 2; break;                               /* WordPrefix */
    case 0x0C: w = 4; break;                               /* DWordPrefix */
    case 0x0E: w = 8; break;                               /* QWordPrefix (its low 32 bits) */
    default: return 0;
    }
    if (k + 1 + w > n)
        return 0;
    *v = p[k + 1] | (w > 1 ? (u32)p[k + 2] << 8 : 0) | (w > 2 ? (u32)p[k + 3] << 16 | (u32)p[k + 4] << 24 : 0);
    *i = k + 1 + w;
    return 1;
}

/* A PackageOp at p[*i]: past its PkgLength, its NumElements back (-1: not a package). */
static int aml_package(const u8 *p, u32 n, u32 *i)
{
    u32 k = *i;
    if (k + 2 >= n || p[k] != 0x12)
        return -1;
    k += 1 + 1 + (p[k + 1] >> 6);               /* (PkgLength: its lead byte, and 0 to 3 more) */
    if (k >= n)
        return -1;
    *i = k + 1;
    return p[k];
}

int k8_aml_pss(const u8 *p, u32 n, struct k8_pss *out, int max)
{
    u32 i = 4, v[6], j;
    int count, e, got = 0;
    if (n < 8 || p[0] != '_' || p[1] != 'P' || p[2] != 'S' || p[3] != 'S')
        return 0;
    count = aml_package(p, n, &i);
    if (count <= 0)
        return 0;
    for (e = 0; e < count; e++) {
        if (aml_package(p, n, &i) != 6)
            return 0;
        for (j = 0; j < 6; j++)
            if (!aml_int(p, n, &i, &v[j]))
                return 0;
        if (got < max) {
            out[got].mhz = v[0], out[got].mw = v[1], out[got].lat_us = v[2], out[got].bm_us = v[3];
            out[got].control = v[4], out[got].status = v[5];
            k8_pss_decode(&out[got]);
            got++;
        }
    }
    return got;
}

u32 k8_vco_mhz(u32 fid)
{
    return fid < 8 ? 2 * k8_fid_mhz(fid) : k8_fid_mhz(fid);
}

static u32 vco_gap(u32 a, u32 b)
{
    u32 x = k8_vco_mhz(a), y = k8_vco_mhz(b);
    return x > y ? x - y : y - x;
}

static int put(struct k8_step *out, int n, int max, u8 kind, u8 fid, u8 vid, u16 wait)
{
    if (n < 0 || n >= max)
        return -1;
    out[n].kind = kind, out[n].fid = fid, out[n].vid = vid, out[n].wait_us = wait;
    return n + 1;
}

int k8_plan(u8 cur_fid, u8 cur_vid, u8 fin_fid, u8 fin_vid, u8 max_vid, u8 max_ramp_vid, const struct k8_timing *t,
            struct k8_step *out, int max)
{
    int n = 0;
    u8 base, tv, fid = cur_fid, vid = cur_vid, tfid, next;
    u32 lim;
    if (!max_ramp_vid || max_ramp_vid > max_vid)
        max_ramp_vid = max_vid;                 /* (a revision without MaxRampVID: MaxVID bounds the ramp too) */
    if (fin_vid < max_vid || cur_vid < max_ramp_vid || fin_fid > 0x3F || fin_vid > 0x3F || !t->mvs_mv)
        return -1;                              /* (a lower code is a higher voltage) */
    if (cur_fid == fin_fid && cur_vid == fin_vid)
        return 0;
    /* Phase 1 (figures 10, 11): the voltage the transition runs at, the RVO above the final's (up in frequency, or
       up in voltage) or above the current's (down in both) */
    base = ((fin_fid & ~1u) > (cur_fid & ~1u) || cur_vid > fin_vid) ? fin_vid : cur_vid;
    lim = k8_vid_mv10(base) + 10u * t->rvo_mv;
    for (tv = base; tv > 0 && k8_vid_mv10((u32)tv - 1) <= lim; tv--) ;
    if (tv < max_ramp_vid)
        tv = max_ramp_vid;
    while (vid > tv) {                          /* (VID-only steps up, each at most MVS) */
        u8 s = (u8)(vid - 1);
        while (s > tv && k8_vid_mv10((u32)s - 1) - k8_vid_mv10(vid) <= 10u * t->mvs_mv)
            s--;
        vid = s;
        n = put(out, n, max, K8_STEP_VID, fid, vid, t->vst_us);
    }
    /* Phase 2 (figures 12-14): an odd FID to the even below it; even FIDs by steps of at most 200 MHz of VCO, the
       farthest toward the target each time (a portal where one end is below 1600 MHz); then the final odd one */
    if (fid != fin_fid) {
        if (fid & 1) {
            fid = (u8)(fid - 1);
            n = put(out, n, max, K8_STEP_FID, fid, vid, t->irt_us);
        }
        tfid = (u8)(fin_fid & ~1u);
        while (fid != tfid && n >= 0) {
            int up = tfid > fid, k;
            next = fid;
            for (k = up ? fid + 2 : fid - 2; up ? k <= tfid : k >= tfid; k += up ? 2 : -2)
                if ((k >= 8 || k == tfid) && vco_gap(fid, (u32)k) <= 200)
                    next = (u8)k;               /* (below 1600 MHz only the target: 10.5.7.1, one P-state there) */
            if (next == fid)
                return -1;                      /* (no step of 200 MHz or less toward it: AMD's tables allow none) */
            fid = next;
            n = put(out, n, max, K8_STEP_FID, fid, vid, t->irt_us);
        }
        if (n >= 0 && fid != fin_fid) {
            if (vco_gap(fid, fin_fid) > 200)
                return -1;
            fid = fin_fid;
            n = put(out, n, max, K8_STEP_FID, fid, vid, t->irt_us);
        }
    }
    /* Phase 3 (figure 15): straight to the final VID */
    if (n >= 0 && vid != fin_vid)
        n = put(out, n, max, K8_STEP_VID, fid, fin_vid, t->vst_us);
    return n;
}
