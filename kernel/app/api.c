/* The GLOS API's entry (PRD §5.6, §10; include/glos/api.h): the far
 * procedure DPMI 0A00h "GLOS" gives a program, a HLT in the host's
 * trampoline page. The function is in EAX; its results go into the frame,
 * and the host's far return follows (kernel/dpmi/host.c). 1: the program
 * becomes an app. 2: the call is to be made again from the same HLT, when a
 * handler of the app's has run (a sleep an interrupt of its own cut short).
 *
 * The API is 2.0's (api2.c and the areas' files). API 1.x (GLOS's first,
 * M6 to M10) is gone since phase B's step 15: a call with its numbers, a
 * program built for it, is refused with GLOS_E_VERSION, and such a program
 * carries on as it would on plain DOS. */
#include "api2int.h"
#include "arch.h"
#include "dpmi.h"
#include "mm.h"
#include "pci.h"
#include "vm.h"
#include "ndm.h"
#include "kprintf.h"

/* DRAW's CACHE for memory of a video card's own that the program has mapped (API 2.11): 4 to 64 KB of it
   write-combining, or uncached again. The pages are looked up in the program's own map, so the range is one it
   may write already; by PCI it is inside one memory range of a video card's, so it is never RAM and never
   another device's. Its pages are mapped again with the cache bits that let the CPU's range through (or keep
   it out: GLOS_CACHE_UC). */
/* (2026-12-25) The caller's own locked XMS block holds phys..phys+bytes (its machine's XMS, or the system VM's) */
static int own_xms_block(u32 phys, u32 bytes)
{
    return xms_locked_has(dctx->machine ? ndm_xms(dctx->machine) : xms_sys(), phys, bytes);
}

/* (2026-12-25) DRAW CACHE for memory of the program's own locked XMS block that it has mapped (0800h): its pages
   write-combining by the PAT (its entry 1: MM_PAT_WC in the program's own entries), or write-back again. A card's
   DMA ring there (DOS-GL's WARP rings in XMS, when DOS memory is short): write-combining, the card may fetch it by
   AGP, which isn't snooped (DOS-GL turns AGP on only for such a ring). WC only with the PAT: an MTRR's range over
   RAM would meet the BIOS's write-back ranges, and WC over WB is undefined (SDM 11.11.4.1).
   (2.45, the owner's choice 12-29) Write-through for a CPU without the PAT (bench A's PII, a Pentium, a 486): PWT
   alone in the program's entries, as every CPU since the 486 has it. Each write goes to memory, so a fetch that
   isn't snooped (the G400's AGP) finds the ring as written; the writes aren't gathered into bursts as WC's are.
   With the PAT, PWT alone is GLOS's WC (its entry 1), so WT there is refused: WC is the one to ask for. Uncached
   and write-back on any CPU. Every cache emptied first, so that neither the card's snooped reads nor the CPU
   meet old lines. */
static u32 cache_xms(u32 lin, u32 phys, u32 bytes, u32 type)
{
    u32 n = bytes >> 12, i, pte, bits;
    if ((type == GLOS_CACHE_WC && !mtrr_pat_wc()) || (type == GLOS_CACHE_WT && mtrr_pat_wc()))
        return GLOS_E_FUNCTION;
    bits = type == GLOS_CACHE_WC ? MM_PAT_WC : type == GLOS_CACHE_WT ? MM_PWT : type == GLOS_CACHE_UC ? MM_UC : 0;
    cpu_caches_flush();
    for (i = 0; i < n; i++) {
        pte = mm_lookup(lin + (i << 12));
        mm_map(lin + (i << 12), phys + (i << 12), (pte & (MM_W | MM_U | MM_MAPPED)) | bits);
    }
    kprintf("GLOS-CACHE xms %s phys=%08x bytes=%x psp=%04x\n", type == GLOS_CACHE_WC ? "wc" : type == GLOS_CACHE_WT
            ? "wt" : type == GLOS_CACHE_UC ? "uc" : "wb", phys, bytes, dctx->psp);
    return 0;
}

static u32 cache_card(u32 lin, u32 bytes, u32 type)
{
    u32 n = bytes >> 12, i, pte, phys;
    int r;
    if ((type != GLOS_CACHE_WC && type != GLOS_CACHE_UC && type != GLOS_CACHE_WB && type != GLOS_CACHE_WT)
        || (lin & 0xFFF) || bytes < 0x1000
        || bytes > 0x100000
        || (bytes & 0xFFF) || lin < USER_BASE || lin + bytes < lin)
        return GLOS_E_ARGUMENT;
    pte = mm_lookup(lin);
    phys = pte & ~0xFFFu;
    for (i = 0; i < n; i++) {
        pte = mm_lookup(lin + (i << 12));
        if ((pte & (1u | MM_U | MM_W)) != (1u | MM_U | MM_W) || (pte & ~0xFFFu) != phys + (i << 12))
            return GLOS_E_ARGUMENT;             /* (not mapped, not the program's to write, or not one run of the card's) */
    }
    if (!pci_video_mem(phys, bytes))            /* (12-25: or the program's own locked XMS block: cache_xms) */
        return own_xms_block(phys, bytes) ? cache_xms(lin, phys, bytes, type) : GLOS_E_ARGUMENT;
    if (type == GLOS_CACHE_WB || type == GLOS_CACHE_WT || bytes > 0x10000 || (bytes & (bytes - 1))
        || (phys & (bytes - 1)))
        return GLOS_E_ARGUMENT;                 /* (a card's: WC or UC, 4 to 64 KB, a power of two, aligned) */
    if (type == GLOS_CACHE_WC) {
        r = mtrr_wc_page(dctx, phys, bytes, 1);
        if (r < 0)
            return r == -1 ? GLOS_E_FUNCTION : r == -2 ? GLOS_E_ARGUMENT : GLOS_E_REFUSED;
    } else {
        mtrr_wc_page(dctx, 0, 0, 0);            /* (its own goes; the MTRR command's stays, with these pages out of it) */
    }
    for (i = 0; i < n; i++) {
        pte = mm_lookup(lin + (i << 12));
        mm_map(lin + (i << 12), phys + (i << 12), (pte & (MM_W | MM_U | MM_MAPPED)) | (type == GLOS_CACHE_WC ? 0x10u : MM_UC));
    }
    return 0;
}

/* (2.19) DRAW CACHE's query: how a range of a video card's memory that the program has mapped is cached as its
   mapping sees it, any number of whole pages. A page is write-combining when its entry lets the CPU's ranges
   through (not PCD and PWT both: GLOS's strictly uncached mapping) and a range makes it WC (GLOS's automatic one,
   the MTRR command's range or page, a program's DRAW CACHE page, the BIOS's). *answer GLOS_CACHE_WC if every
   page is, GLOS_CACHE_UC if none, GLOS_CACHE_MIXED if some. 0, or GLOS_E_ARGUMENT (not such a range). */
u32 glos_cache_query(u32 lin, u32 bytes, u32 *answer)
{
    u32 i, n, wc = 0, wt = 0;
    if ((lin & 0xFFF) || !bytes || (bytes & 0xFFF) || lin < USER_BASE || lin + bytes < lin)
        return GLOS_E_ARGUMENT;
    n = bytes >> 12;
    for (i = 0; i < n; i++) {
        u32 pte = mm_lookup(lin + (i << 12)), phys = pte & ~0xFFFu;
        if ((pte & (1u | MM_U)) != (1u | MM_U))
            return GLOS_E_ARGUMENT;             /* (not mapped, or not the program's) */
        if (!pci_video_mem(phys, 0x1000)) {     /* (12-25: or its own locked XMS block's: WC by the PAT, 2.45 WT
                                                   without it) */
            if (!own_xms_block(phys, 0x1000))
                return GLOS_E_ARGUMENT;
            if ((pte & 0x18u) == MM_PAT_WC)
                mtrr_pat_wc() ? wc++ : wt++;
            continue;
        }
        if ((pte & 0x18u) != 0x18u && mtrr_is_wc(phys))
            wc++;
    }
    *answer = wc == n ? GLOS_CACHE_WC : wt == n ? GLOS_CACHE_WT : wc || wt ? GLOS_CACHE_MIXED : GLOS_CACHE_UC;
    return 0;
}

/* How the CPU caches a range within one of the running program's own DOS blocks, or of a video card's memory
   that it has mapped (DRAW's CACHE): 0, GLOS_E_ARGUMENT (not such a range, or not a type), GLOS_E_FUNCTION (this
   CPU can't), GLOS_E_REFUSED (a card's: the CPU's ranges don't allow it, or another program has one). */
u32 glos_cache_range(u32 lin, u32 bytes, u32 type)
{
    const struct dosblk *d;
    u32 end = lin + bytes;
    int r;
    if (!dctx)
        return GLOS_E_ARGUMENT;
    if (lin >= 0x110000u)
        return cache_card(lin, bytes, type);
    for (d = dctx->dosblks; d; d = d->next) {
        u32 b = (u32)d->seg << 4, e = b + ((u32)vm_rd16(((u32)d->seg - 1) << 4 | 3) << 4);   /* (its MCB's size) */
        if (lin >= b && end <= e && end > lin)
            break;
    }
    if (!d)
        return GLOS_E_ARGUMENT;
    r = mtrr_set(dctx, lin, bytes, type);
    return r == -1 ? GLOS_E_FUNCTION : r ? GLOS_E_ARGUMENT : 0;
}

int glos_api(struct trapframe *tf)
{
    tf->eflags &= ~FL_CF;
    if ((tf->eax >> 16) == 2)
        return api2_call(tf);
    tf->eax = GLOS_E_VERSION;                   /* (1.x's numbers: its majors were in INIT's EBX, not here) */
    tf->eflags |= FL_CF;
    return 0;
}
