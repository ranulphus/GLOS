/* Descriptors and selectors (supervisor.md §12.1, §13: 0000h-000Dh). Each
 * context has an LDT of 8192 entries that only the host writes, of which a page
 * (512) has memory at first, more as its clients want them; the rest read as
 * zeros (until 2026-11-20 all 64 KB had memory from the start; the memory diet). A client's
 * selector has TI set and RPL 3; 0000h hands out indices from 16 up, so
 * selectors 04h-7Ch stay free for 000Dh. A descriptor a client sets must be
 * a code or data segment of DPL 3: no gates, no system segments. The base
 * is not checked: a segment over the kernel's addresses still meets its
 * supervisor-only pages. */
#include "glos/shlib.h"
#include "arch.h"
#include "dpmi.h"
#include "io.h"
#include "kprintf.h"
#include "mm.h"

static u32 *slot(u16 sel) { return &dctx->ldt[(sel >> 3) * 2]; }

static void put(u32 i, u32 base, u32 limit, u8 access, u8 flags)
{
    u32 *d = &dctx->ldt[i * 2];
    if (limit > 0xFFFFF) {
        limit >>= 12;
        flags |= 0x80;                          /* G: in pages */
    } else {
        flags &= (u8)~0x80;
    }
    d[0] = (limit & 0xFFFF) | (base << 16);
    d[1] = ((base >> 16) & 0xFF) | ((u32)access << 8) | (limit & 0xF0000) | ((u32)(flags & 0xF0) << 16)
         | (base & 0xFF000000u);
}

void ldt_init(struct dpmi_ctx *c)
{
    memset(c->ldt, 0, c->ldt_cap * 8);
    memset(c->ldt_used, 0, c->ldt_cap);
    c->ldt_used[0] = 1;
}

/* The current context's LDT made `cap` entries (more than now): the pages for the new entries given frames (the
   LDT stays where it is), its owners' table made bigger, and LDTR's limit raised to them. -1 without memory
   (nothing changed that matters: pages backed early read as zeros as before).
   (2026-12-17) LDTR's limit is the backed entries', not the whole window's: a selector past them is past the limit,
   and LAR, LSL, VERR and VERW answer "not valid" without the CPU reading its descriptor. With the whole window's
   limit, a real 486 (bench C) page-faulted in LAR of 1007h (DOS/4GW's selector probe at its start: GLPLAY; and
   LARPROBE), reading the window's unbacked page, the zero frame mapped read-only; 86Box reads it. The zero frames
   stay mapped past the limit: 86Box's VERR reads a descriptor there all the same. */
static int ldt_grow(u32 cap)
{
    u32 old_cap = dctx->ldt_cap, f;
    u8 *used = kmalloc(cap), *old_used = dctx->ldt_used;

    if (!used || mm_win_back(dctx->ldt + old_cap * 2, (cap - old_cap) * 8) != 0) {
        if (used)
            kfree(used);
        return -1;
    }
    memset(used, 0, cap);
    f = irq_save();
    memcpy(used, old_used, old_cap);
    dctx->ldt_used = used;
    dctx->ldt_cap = cap;
    cpu_set_ldt(dctx->ldt, cap * 8 - 1);        /* (the loaded context's: dctx is the one loaded) */
    irq_restore(f);
    kfree(old_used);
    return 0;
}

int ldt_alloc(u32 n)
{
    u32 i, k;
    if (!n || n > LDT_ENTRIES - SEL_FIRST)
        return -1;
    while (SEL_FIRST + n > dctx->ldt_cap && dctx->ldt_cap < LDT_ENTRIES)
        if (ldt_grow(dctx->ldt_cap * 2) != 0)
            return -1;
again:
    for (i = SEL_FIRST; i + n <= dctx->ldt_cap; i++) {
        for (k = 0; k < n && !dctx->ldt_used[i + k]; k++) ;
        if (k == n) {
            for (k = 0; k < n; k++)
                dctx->ldt_used[i + k] = (u8)dctx->nlv;     /* the client level it belongs to */
            return (int)i;
        }
        i += k;
    }
    if (dctx->ldt_cap < LDT_ENTRIES && ldt_grow(dctx->ldt_cap * 2) == 0)
        goto again;
    return -1;
}

u16 ldt_new(u32 base, u32 limit, u8 access, u8 flags)
{
    int i = ldt_alloc(1);
    if (i < 0)
        return 0;
    put((u32)i, base, limit, access, flags);
    return (u16)((u32)i * 8 | 7);
}

/* "MS-DOS" 0100h: a data selector over the LDT's own pages, read-only:
   reading descriptors is all that is safe (a client that could write it
   could make a call gate into ring 0). Made once, as the first client's. */
int ldt_alias_sel(void)
{
    if (!dctx->ldt_alias) {
        u32 nlv = dctx->nlv;
        /* (the whole LDT first, so that the alias's pages never move: few clients ask for one) */
        if (dctx->ldt_cap < LDT_ENTRIES && ldt_grow(LDT_ENTRIES) != 0)
            return 0;
        if (lin_alias(LDT_ALIAS_LIN, dctx->ldt, LDT_ENTRIES * 8) != 0)
            return 0;
        dctx->nlv = 1;
        dctx->ldt_alias = ldt_new(LDT_ALIAS_LIN, LDT_ENTRIES * 8 - 1, 0xF2, 0x00);
        dctx->nlv = nlv;
    }
    return dctx->ldt_alias != 0;
}

int ldt_valid(u16 sel)
{
    u32 i = sel >> 3;
    return (sel & 4) && dctx && i < dctx->ldt_cap && dctx->ldt_used[i];
}

int ldt_free(u16 sel)
{
    if (!ldt_valid(sel))
        return -1;
    dctx->ldt_used[sel >> 3] = 0;
    slot(sel)[0] = slot(sel)[1] = 0;
    return 0;
}

static void get(u16 sel, u32 *lo, u32 *hi)
{
    if (sel & 4) {
        if (ldt_valid(sel)) {
            *lo = slot(sel)[0];
            *hi = slot(sel)[1];
            return;
        }
        *lo = *hi = 0;
        return;
    }
    *hi = cpu_desc_hi(sel);                     /* the GDT's ring-3 selectors (BIOS, trampoline data) */
    *lo = 0;
    if ((sel & ~3) == SEL_BIOS || sel == SEL_BIOS5B)
        *lo = 0xFFFF | (0x400u << 16);
    else if (sel == SEL_TRAMPD)
        *lo = 0xFFF | ((TRAMP_LIN & 0xFFFF) << 16);
    else
        *hi = 0;
}

static u32 desc_base(u32 lo, u32 hi) { return (lo >> 16) | ((hi & 0xFF) << 16) | (hi & 0xFF000000u); }

static u32 desc_limit(u32 lo, u32 hi)
{
    u32 l = (lo & 0xFFFF) | (hi & 0xF0000);
    return (hi & (1u << 23)) ? (l << 12) | 0xFFF : l;
}

u32 sel_base(u16 sel)
{
    u32 lo, hi;
    get(sel, &lo, &hi);
    return desc_base(lo, hi);
}

u32 sel_limit(u16 sel)
{
    u32 lo, hi;
    get(sel, &lo, &hi);
    return desc_limit(lo, hi);
}

void sel_set_base(u16 sel, u32 base)
{
    u32 *d = slot(sel);
    d[0] = (d[0] & 0xFFFF) | (base << 16);
    d[1] = (d[1] & 0x00FFFF00u) | ((base >> 16) & 0xFF) | (base & 0xFF000000u);
}

void sel_set_limit(u16 sel, u32 limit)
{
    u32 *d = slot(sel), hi = d[1];
    if (limit > 0xFFFFF) {
        limit >>= 12;
        hi |= 1u << 23;
    } else {
        hi &= ~(1u << 23);
    }
    d[0] = (d[0] & 0xFFFF0000u) | (limit & 0xFFFF);
    d[1] = (hi & ~0xF0000u) | (limit & 0xF0000);
}

int sel_set_desc(u16 sel, u32 lo, u32 hi)
{
    u32 access = (hi >> 8) & 0xFF;
    if (!ldt_valid(sel) || !(access & 0x10) || ((access >> 5) & 3) != 3)
        return -1;                              /* a system descriptor or a gate, or not DPL 3 */
    slot(sel)[0] = lo;
    slot(sel)[1] = hi;
    return 0;
}

void sel_get_desc(u16 sel, u32 *lo, u32 *hi) { get(sel, lo, hi); }

/* sel:off and the len bytes after it, inside the segment (expand-down data
   segments included): the linear address. (The descriptor read once: every
   copy to or from a client comes this way.) */
int sel_lin(u16 sel, u32 off, u32 len, u32 *lin)
{
    u32 lo, hi, limit, end = off + (len ? len - 1 : 0);
    get(sel, &lo, &hi);
    if (!(hi & 0x8000) || !(hi & 0x1000) || end < off)  /* not present, not code or data, or wraps */
        return -1;
    limit = desc_limit(lo, hi);
    if ((hi & 0x0C00) == 0x0400) {              /* expand-down data */
        u32 top = (hi & (1u << 22)) ? 0xFFFFFFFFu : 0xFFFF;
        if (off <= limit || end > top)
            return -1;
    } else if (end > limit) {
        return -1;
    }
    *lin = desc_base(lo, hi) + off;
    return 0;
}

/* The host's own copies reach only what the client may: conventional
   memory and the HMA, the user region, the PCI window. A segment over the
   kernel would otherwise have the host write there for it. */
static int user_range(u32 lin, u32 n)
{
    u32 end = lin + n;
    if (end < lin)
        return 0;
    return end <= 0x110000 || (lin >= USER_BASE && end <= USER_END) || (lin >= PHYS_WINDOW && end <= 0xFFC00000u);
}

int user_rd(u16 sel, u32 off, void *dst, u32 n)
{
    u32 lin;
    if (sel_lin(sel, off, n, &lin) != 0 || !user_range(lin, n))
        return -1;
    return ucopy(dst, (const void *)lin, n) ? -1 : 0;
}

/* (A buffer touching the context's shared library's code is refused before a byte is written: those frames are
   every program's that maps the copy. CR0.WP would fault the write and fail it too, but only part way through;
   docs/v1/shared-toolkit-plan.md 11.3.) */
int user_wr(u16 sel, u32 off, const void *src, u32 n)
{
    u32 lin;
    if (sel_lin(sel, off, n, &lin) != 0 || !user_range(lin, n))
        return -1;
    if (dctx->shlib_lin && lin < dctx->shlib_lin + GLOS_MOD_PART && lin + n > dctx->shlib_lin)
        return -1;
    return ucopy((void *)lin, src, n) ? -1 : 0;
}
