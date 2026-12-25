/* Linear and physical memory (supervisor.md §12.3, §12.4; 0500h-0503h,
 * 0800h/0801h). Blocks live in the user region from 4 MB, kept in address
 * order; a new one goes in the lowest gap that fits at or above the
 * context's first block, never below it (DJGPP's sbrk counts on that).
 * GLOS has no paging to disk, but as under CWSDPMI a page of 0501h/0503h
 * memory gets its frame, zeroed, when it is first touched (lin_fault(),
 * from the host's page faults and the kernel's own accesses): GLQuake's
 * UNIX_SBRK heap takes nearly all the memory 0500h reports and touches a
 * little of it (M4e). A frame that isn't there when it is touched is the
 * client's page fault. A resize stays in place when the pages after the
 * block are free, and otherwise moves the block by mapping its frames (and
 * its pages still to be backed) elsewhere. 0500h keeps a reserve back for
 * page tables and the kernel, and reports the rest exactly: programs
 * allocate all of it.
 *
 * Physical mappings (0800h): linear = physical below 110000h (the identity
 * map) and in the PCI window E0000000h-FFBFFFFFh, uncached; elsewhere at a
 * fresh linear range. */
#include "glos/shlib.h"
#include "arch.h"
#include "ndm.h"
#include "dpmi.h"
#include "gpu.h"
#include "kprintf.h"
#include "mm.h"

#define RESERVE   256u                          /* frames kept back: page tables and the kernel's own */


static u32 pages_of(u32 bytes) { return (bytes + 4095) >> 12; }

static u32 floor_lin(void) { return dctx->lin_floor ? dctx->lin_floor : USER_BASE; }

/* The lowest place for size bytes at or above floor, or 0. */
static u32 place(u32 size, u32 floor, const struct block *skip)
{
    u32 at = floor;
    struct block *b;
    for (b = dctx->blocks; b; b = b->next) {
        if (b == skip || b->lin + b->size <= at || b->lin >= PHYS_WINDOW)
            continue;
        if (b->lin >= at + size)
            break;
        at = b->lin + b->size;
    }
    return at >= floor && at + size <= USER_END && at + size > at ? at : 0;
}

static void insert(struct block *n)
{
    struct block **pp = &dctx->blocks;
    while (*pp && (*pp)->lin < n->lin)
        pp = &(*pp)->next;
    n->next = *pp;
    *pp = n;
}

static void unlink(struct block *n)
{
    struct block **pp;
    for (pp = &dctx->blocks; *pp; pp = &(*pp)->next)
        if (*pp == n) {
            *pp = n->next;
            return;
        }
}

static struct block *by_handle(u32 h)
{
    struct block *b;
    for (b = dctx->blocks; b && b->handle != h; b = b->next) ;
    return b && b->kind == BK_MEM ? b : 0;
}

/* A page's new frame f, zeroed, and as the client left it: not accessed,
   not written. 0506h reports those bits (0401h says so), and the filling,
   through the page's own address, was the host's doing, not the client's. */
static void fresh(u32 lin, u32 f)
{
    memset((void *)lin, 0, 4096);
    mm_map(lin, f, MM_W | MM_U);
}

/* Fresh zeroed frames for pages [from, to) of a block at lin; -1 (with
   those pages unmapped again) when memory runs out. */
static int commit(u32 lin, u32 from, u32 to)
{
    u32 i;
    for (i = from; i < to; i++) {
        u32 f = mm_avail_frames() > RESERVE / 2 && (!dctx->frame_cap || dctx->frames + dctx->lazy < dctx->frame_cap)
                    ? pmm_alloc() : 0;
        if (!f || mm_map(lin + (i << 12), f, MM_W | MM_U) != 0) {
            if (f)
                pmm_free(f);
            while (i-- > from)
                pmm_free(mm_unmap(lin + (i << 12)));
            return -1;
        }
        fresh(lin + (i << 12), f);
        dctx->frames++;
    }
    return 0;
}

/* Pages [from, to) of a block at lin to be backed when first touched; -1
   (with those pages unmapped again) without page tables, past the session's
   cap (its profile's memory, which counts these too), or past three times
   the physical memory the context could have: a program that allocates
   until 0501h fails and then touches it all would otherwise find out only
   at a page fault (CWSDPMI's virtual size in Loop A is 190 MB of 64).
   Nor more than is free now to a client that has itself already filled as
   much as is still free (2026-12-16, GLOS's REPORT: a realloc that doubled
   its block got 64 MB on a PC with less, and its program the page fault at
   57 MB where malloc should have said NULL). Such a client writes what it
   is given (malloc until NULL, a growing buffer), so it is told no while
   the memory is still there; one that reserves far more than it touches
   (GLQuake's 50 MB UNIX_SBRK heap in one 0503h, then DOS-GL's own blocks
   beside it) has filled little of it and still gets what isn't backed. */
/* A refusal of reserve's, said once a client for each kind (a refused 0501h or 0503h ends, as often as not, in the
   program's own error exit with nothing of GLOS's to say why: GLQuake's code 255 on the 64 MB Loop A PC, 12-16). */
static int refused(u32 kind, const char *what, u32 n, u32 free)
{
    if (!(dctx->refused_said & kind)) {
        dctx->refused_said |= (u8)kind;
        kprintf("GLOS-DPMI %s psp=%04x asked_kb=%u free_kb=%u held_kb=%u unbacked_kb=%u cap_kb=%u\n", what, dctx->psp,
                n * 4, free * 4, dctx->frames * 4, dctx->lazy * 4, dctx->frame_cap * 4);
    }
    return -1;
}

static int reserve(u32 lin, u32 from, u32 to)
{
    u32 i, n = to - from, avail = mm_avail_frames(), free = avail > RESERVE ? avail - RESERVE : 0;
    if (dctx->frame_cap && dctx->frames + dctx->lazy + n > dctx->frame_cap)
        return refused(1, "capped", n, free);
    if (dctx->frames + dctx->lazy + n > 3 * (dctx->frames + avail))
        return refused(2, "overcommit", n, free);
    if (n > free && dctx->frames >= free)
        return refused(4, "filled", n, free);
    for (i = from; i < to; i++) {
        if (mm_lazy(lin + (i << 12)) != 0) {
            u32 j = i;                          /* (the pages marked so far: unmarked, uncounted) */
            while (j-- > from)
                mm_unmap(lin + (j << 12));
            dctx->lazy -= i - from;
            return -1;
        }
        dctx->lazy++;
    }
    return 0;
}

static void release(u32 lin, u32 from, u32 to)
{
    u32 i, f, pte;
    for (i = from; i < to; i++) {
        pte = mm_lookup(lin + (i << 12));
        if ((f = mm_unmap(lin + (i << 12))) != 0 && !(pte & MM_MAPPED)) {
            pmm_free(f);
            dctx->frames--;
        } else if (!(pte & 1) && (pte & MM_LAZY)) {
            dctx->lazy--;
        }
    }
}

/* A page fault at lin (the client's, or the kernel's touching the client's
   memory): a page still to be backed gets its zeroed frame. 1 when it did.
   One that can't be (no memory left) is the client's page fault: said once
   for the context (GLOS-WARN dpmi-no-memory), since all the client shows is
   a fault inside its malloc or memset (bench C's GLQuake, 2026-11-27), and a
   client that retries would fill the serial log at ~10 ms a line. */
int lin_fault(u32 lin)
{
    u32 pte, f = 0;
    if (!dctx || lin < USER_BASE || lin >= USER_END)
        return 0;
    pte = mm_lookup(lin);
    if ((pte & 1) || !(pte & MM_LAZY))
        return 0;
    if (mm_avail_frames() <= RESERVE / 4 || !(f = pmm_alloc()) || mm_map(lin & ~0xFFFu, f, MM_W | MM_U) != 0) {
        if (f)
            pmm_free(f);
        if (!dctx->oom_warned) {
            dctx->oom_warned = 1;
            kprintf("GLOS-WARN dpmi-no-memory lin=%08x psp=%04x free_kb=%u held_kb=%u unbacked_kb=%u\n", lin,
                    dctx->psp, mm_avail_frames() * 4, dctx->frames * 4, dctx->lazy * 4);
        }
        return 0;
    }
    fresh(lin & ~0xFFFu, f);                    /* (the access that faulted is made again, and sets its own bits) */
    dctx->lazy--;
    dctx->frames++;
    return 1;
}

/* (CR0.WP, 2026-12-14) The kernel wrote a client's present, read-only page (a write fault from ring 0 at a user
   address). Before CR0.WP such a write went through, whatever the page's bit said. Now:
   - under ucopy or a try_* helper (fixup: user_wr, the API's results) the call fails, as for any bad buffer, the
     page left as it is: 0, the fixup's;
   - elsewhere (a direct write no fixup covers: never a panic for a program's choice of buffer), said once for the
     kernel's code there (GLOS-WARN kernel-ro-write), a path to move to ucopy:
     - the client's own memory (a page it made read-only with 0507h): made writable again and the write made, as
       before CR0.WP (how=own);
     - memory not its own (MM_MAPPED: a kernel page shown to it read-only, lin_alias's LDT alias; the shared
       toolkit's code): the client given a private copy of the page to write (how=copy), so nothing shared is
       written for it (before CR0.WP, a client's buffer in the LDT alias had the kernel write its LDT: a
       descriptor of its choice, a call gate into ring 0).
   0 for anything else too: not a client's page, not present, writable already. */
/* (The shared toolkit's S6, plan 11.1: a debugger's breakpoint in a shared library's code) The page at lin, one of
   the context's library's code pages (present, read-only, MM_MAPPED: the copy's frame, every user's), made the
   context's own: a frame of its own with the shared one's bytes, mapped read-only for the program as before (and
   release() frees it at the end, as any frame of its own). Its frame, for the caller to write through kmap; 0 if
   it can't be (not such a page, no memory). *made: 1 if this call copied it. A page that is the context's already
   (copied before): its frame. The context loaded. */
u32 lin_private(u32 lin, int *made)
{
    u32 pte, f;
    void *src, *dst;
    *made = 0;
    if (!dctx || lin < USER_BASE || lin >= USER_END)
        return 0;
    pte = mm_lookup(lin);
    if ((pte & 5) != 5 || (pte & MM_W))
        return 0;
    if (!(pte & MM_MAPPED))
        return pte & ~0xFFFu;
    if (mm_avail_frames() <= RESERVE / 4 || !(f = pmm_alloc()))
        return 0;
    src = kmap(pte & ~0xFFFu);
    dst = kmap(f);
    memcpy(dst, src, 4096);
    kunmap(dst);
    kunmap(src);
    if (mm_map(lin & ~0xFFFu, f, MM_U | (pte & MM_UC)) != 0) {
        pmm_free(f);
        return 0;
    }
    dctx->frames++;
    *made = 1;
    return f;
}

int lin_ro_write(u32 lin, int fixup, u32 eip)
{
    static u32 said[8];
    u32 pte, f, k, i;
    void *src, *dst;
    if (!dctx || lin < USER_BASE || lin >= USER_END)
        return 0;
    pte = mm_lookup(lin);
    if ((pte & 5) != 5 || (pte & MM_W) || fixup)
        return 0;
    if (pte & MM_MAPPED) {
        if (mm_avail_frames() <= RESERVE / 4 || !(f = pmm_alloc()))
            return 0;
        src = kmap(pte & ~0xFFFu);
        dst = kmap(f);
        memcpy(dst, src, 4096);
        kunmap(dst);
        kunmap(src);
        mm_map(lin & ~0xFFFu, f, MM_W | MM_U | (pte & MM_UC));     /* (its own now: release() frees it) */
        dctx->frames++;
    } else {
        mm_map(lin & ~0xFFFu, pte & ~0xFFFu, (pte & (MM_U | MM_UC | 0x60)) | MM_W);
    }
    for (i = 0, k = 0; i < 8 && said[i] && said[i] != eip; i++)
        ;
    if (i < 8 && !said[i]) {
        said[i] = eip;
        k = 1;
    }
    if (lin - LDT_ALIAS_LIN < LDT_ENTRIES * 8 && (pte & MM_MAPPED))   /* (ROSS's review: loud, every time: the
                                                   client's LDT alias no longer shows its LDT from here, and an
                                                   extender reading descriptors through it, as HDPMI does, gets
                                                   stale ones: a crash later, far from here) */
        kprintf("GLOS-WARN kernel-ro-write how=copy kind=ldt-alias lin=%08x eip=%p psp=%04x (its LDT alias stale "
                "from here)\n", lin, eip, dctx->psp);
    else if (k)
        kprintf("GLOS-WARN kernel-ro-write lin=%08x eip=%p how=%s psp=%04x\n", lin, eip,
                (pte & MM_MAPPED) ? "copy" : "own", dctx->psp);
    return 1;
}

/* 0600h: the region's pages still to be backed get their frames now (an
   IRQ handler's memory, say). */
int lin_lock(u32 lin, u32 size)
{
    u32 p, end = lin + size;
    if (!dctx || !size || end < lin)
        return 0;
    for (p = lin & ~0xFFFu; p < end; p += 4096) {
        u32 pte = mm_lookup(p);
        if (!(pte & 1) && (pte & MM_LAZY) && !lin_fault(p))
            return 0x8013;
    }
    return 0;
}

int lin_alloc(u32 size, struct block **out)
{
    struct block *b;
    u32 lin;
    if (!size)
        return 0x8021;                          /* invalid value */
    size = pages_of(size) << 12;
    if (!(lin = place(size, floor_lin(), 0)))
        return 0x8012;                          /* linear memory unavailable */
    if (!(b = kmalloc(sizeof *b)))
        return 0x8013;
    if (reserve(lin, 0, size >> 12) != 0) {
        kfree(b);
        return 0x8013;                          /* physical memory unavailable */
    }
    b->handle = ++dctx->next_handle;
    b->phys = 0;                                /* (12-25: set where it is a mapping of physical memory) */
    b->lin = lin;
    b->size = size;
    b->kind = BK_MEM;
    b->level = (u8)dctx->nlv;
    insert(b);
    if (!dctx->lin_floor)
        dctx->lin_floor = lin;
    *out = b;
    return 0;
}

int lin_free(u32 handle)
{
    struct block *b = by_handle(handle);
    if (!b)
        return 0x8023;                          /* invalid handle */
    release(b->lin, 0, b->size >> 12);
    unlink(b);
    kfree(b);
    return 0;
}

/* A linear address inside one of the client's own memory blocks. */
int lin_in_block(u32 lin)
{
    struct block *b;
    for (b = dctx->blocks; b; b = b->next)
        if (b->kind == BK_MEM && lin >= b->lin && lin < b->lin + b->size)
            return 1;
    return 0;
}

/* 0504h ([DPMI1.0]): size bytes at lin (0: the lowest place above the
   floor), committed now or left for 0507h to commit; no floor of its own. */
int lin_alloc_at(u32 lin, u32 size, int now, struct block **out)
{
    struct block *b;
    if (!size || (lin & 0xFFF))
        return lin ? 0x8025 : 0x8021;
    size = pages_of(size) << 12;
    if (lin) {
        if (lin < USER_BASE || lin + size > USER_END || lin + size < lin || place(size, lin, 0) != lin)
            return 0x8012;                      /* not free there */
    } else if (!(lin = place(size, floor_lin(), 0))) {
        return 0x8012;
    }
    if (!(b = kmalloc(sizeof *b)))
        return 0x8013;
    if (now && reserve(lin, 0, size >> 12) != 0) {
        kfree(b);
        return 0x8013;
    }
    b->handle = ++dctx->next_handle;
    b->phys = 0;                                /* (12-25: set where it is a mapping of physical memory) */
    b->lin = lin;
    b->size = size;
    b->kind = BK_MEM;
    b->level = (u8)dctx->nlv;
    insert(b);
    *out = b;
    return 0;
}

int lin_resize(u32 handle, u32 size, struct block **out)
{
    return lin_resize2(handle, size, 1, out);
}

/* now: the pages it grows by are committed (0503h always; 0505h asks). */
int lin_resize2(u32 handle, u32 size, int now, struct block **out)
{
    struct block *b = by_handle(handle), *n;
    u32 old, want, lin, i;
    if (!b)
        return 0x8023;
    if (!size)
        return 0x8021;
    old = b->size >> 12;
    want = pages_of(size);
    *out = b;
    if (want <= old) {
        release(b->lin, want, old);
        b->size = want << 12;
        return 0;
    }
    n = b->next;
    if ((!n || n->lin >= b->lin + (want << 12)) && b->lin + (want << 12) <= USER_END) {
        if (now && reserve(b->lin, old, want) != 0)     /* room after it: grow in place */
            return 0x8013;
        b->size = want << 12;
        return 0;
    }
    if (!(lin = place(want << 12, floor_lin(), b)))     /* move it: its frames go along */
        return 0x8012;
    if (now && reserve(lin, old, want) != 0)
        return 0x8013;
    for (i = 0; i < old; i++) {                 /* with their attributes; uncommitted pages stay so (0507h) */
        u32 pte = mm_lookup(b->lin + (i << 12)), f = mm_unmap(b->lin + (i << 12));
        if (f)
            mm_map(lin + (i << 12), f, MM_U | (pte & (MM_W | MM_UC | MM_MAPPED)));
        else if (pte & MM_LAZY)
            mm_lazy(lin + (i << 12));           /* (still to be backed, there) */
    }
    unlink(b);
    b->lin = lin;
    b->size = want << 12;
    insert(b);
    return 0;
}

void lin_free_all(struct dpmi_ctx *c)
{
    while (c->blocks) {
        struct block *b = c->blocks;
        c->blocks = b->next;
        if (b->kind != BK_PHYS)
            release(b->lin, 0, b->size >> 12);
        else
            for (u32 i = 0; i < b->size >> 12; i++)
                mm_unmap(b->lin + (i << 12));
        kfree(b);
    }
}

void lin_free_level(u32 level)
{
    struct block **pp = &dctx->blocks;
    while (*pp) {
        struct block *b = *pp;
        if (b->level < level) {
            pp = &b->next;
            continue;
        }
        if (b->kind != BK_PHYS)
            release(b->lin, 0, b->size >> 12);
        else
            for (u32 i = 0; i < b->size >> 12; i++)
                mm_unmap(b->lin + (i << 12));
        *pp = b->next;
        kfree(b);
    }
}

void lin_info(u32 *o)
{
    u32 avail = mm_avail_frames(), lin_free = 0, at = USER_BASE, largest = 0, gap;
    struct block *b;
    for (b = dctx->blocks; b; b = b->next) {    /* the user region's free pages, and its largest gap */
        if (b->lin >= PHYS_WINDOW)
            continue;
        if (b->lin > at) {
            gap = (b->lin - at) >> 12;
            lin_free += gap;
            if (b->lin >= floor_lin() && gap > largest)
                largest = gap;
        }
        if (b->lin + b->size > at)
            at = b->lin + b->size;
    }
    gap = (USER_END - at) >> 12;
    lin_free += gap;
    if (gap > largest)
        largest = gap;
    avail = avail > RESERVE ? avail - RESERVE : 0;
    gap = avail / 1024 + 1;                     /* page tables for that many pages */
    avail = avail > gap ? avail - gap : 0;
    if (dctx->frame_cap) {                      /* the session's profile's cap */
        gap = dctx->frames + dctx->lazy < dctx->frame_cap ? dctx->frame_cap - dctx->frames - dctx->lazy : 0;
        if (avail > gap)
            avail = gap;
    }
    if (largest > avail)
        largest = avail;
    o[0] = largest << 12;                       /* the largest block, in bytes */
    o[1] = avail;                               /* pages: most unlocked, */
    o[2] = avail;                               /* most locked, */
    o[3] = (USER_END - USER_BASE) >> 12;        /* linear space, */
    o[4] = avail + dctx->frames;                /* unlocked in all, */
    o[5] = avail;                               /* free, */
    o[6] = avail + dctx->frames;                /* physical in all, */
    o[7] = lin_free;                            /* free linear space */
    o[8] = 0xFFFFFFFFu;                         /* no paging file */
    o[9] = o[10] = o[11] = 0xFFFFFFFFu;
}

int phys_map(u32 phys, u32 size, u32 *lin)
{
    struct block *b;
    u32 off = phys & 0xFFF, base = phys & ~0xFFFu, n = pages_of(size + off), at, i;
    if (!size || phys + size < phys)
        return 0x8021;
    if (dctx->app && gpu_guards(phys, size))
        return 0x8012;                          /* (an app: the Matrox card's registers and memory are GLOS_FN_GPU's,
                                                   behind the GPU lock: M8) */
    if (phys + size <= 0x110000) {              /* the identity map (a machine's client: its machine's own first MB,
                                                   its text screen at B8000h: N6d) */
        *lin = phys;
        return 0;
    }
    if (dctx->machine && !ndm_lfb_ok(phys, size))
        return 0x8021;                          /* (a machine has no device of the PC's but, full-screen, its card's
                                                   linear frame buffer, N6f.4, and its other memory BARs, N6g.2) */
    if (base >= PHYS_WINDOW && base + (n << 12) <= 0xFFC00000u && base + (n << 12) > base)
        at = base;
    else if (!(at = place(n << 12, USER_BASE, 0)))
        return 0x8012;
    if (!(b = kmalloc(sizeof *b)))
        return 0x8013;
    for (i = 0; i < n; i++)
        if (mm_map(at + (i << 12), base + (i << 12), MM_W | MM_U | mtrr_dev_flags(base + (i << 12))) != 0) {
            while (i--)
                mm_unmap(at + (i << 12));
            kfree(b);
            return 0x8013;
        }
    b->handle = 0;
    b->phys = 0;                                /* (12-25: set where it is a mapping of physical memory) */
    b->lin = at;
    b->size = n << 12;
    b->phys = base;                             /* (dpmi_phys_maps: an XMS block mapped) */
    b->kind = BK_PHYS;
    b->level = (u8)dctx->nlv;
    insert(b);
    *lin = at + off;
    return 0;
}

/* (2026-12-25) One of c's 0800h mappings of physical memory covers part of phys..phys+size: 1. A machine's XMS
   (xms.c) won't free or resize a block its client still has mapped (DOS-GL's ring in a locked block, 0800h:
   ndm_lfb_ok): its frames would go to others while the client could still write them. */
int dpmi_phys_maps(const struct dpmi_ctx *c, u32 phys, u32 size)
{
    const struct block *b;
    for (b = c ? c->blocks : 0; b; b = b->next)
        if (b->kind == BK_PHYS && b->phys && b->phys < phys + size && phys < b->phys + b->size)
            return 1;
    return 0;
}

/* A window's pixels (mm_win_alloc's pages at kmem) into the context, for
   its app to draw in: at 80000000h or above, clear of the blocks a program
   asks for, which go up from 4 MB and must stay in order (§12.3). Undone
   by phys_unmap(); the frames are the window's, and stay. 0, or a DPMI
   error. */
int win_map(const void *kmem, u32 bytes, u32 *lin)
{
    struct block *b;
    u32 n = pages_of(bytes), at, i;
    if (!n || !(at = place(n << 12, 0x80000000u, 0)))
        return 0x8012;
    if (!(b = kmalloc(sizeof *b)))
        return 0x8013;
    for (i = 0; i < n; i++)
        if (mm_map(at + (i << 12), mm_win_frame((const u8 *)kmem + (i << 12)), MM_W | MM_U | MM_MAPPED) != 0) {
            while (i--)
                mm_unmap(at + (i << 12));
            kfree(b);
            return 0x8013;
        }
    b->handle = 0;
    b->phys = 0;                                /* (12-25: set where it is a mapping of physical memory) */
    b->lin = at;
    b->size = n << 12;
    b->kind = BK_PHYS;
    b->level = (u8)dctx->nlv;
    insert(b);
    *lin = at;
    return 0;
}

/* Addresses in the context with nothing behind them yet (an app's view of
   the card: kernel/gfx/gpu.c maps what is its own), at 80000000h or above
   as win_map's. Undone by phys_unmap(). 0, or a DPMI error. */
int lin_reserve(u32 bytes, u32 *lin)
{
    struct block *b;
    u32 n = pages_of(bytes), at;
    if (!n || !(at = place(n << 12, 0x80000000u, 0)))
        return 0x8012;
    if (!(b = kmalloc(sizeof *b)))
        return 0x8013;
    b->handle = 0;
    b->phys = 0;                                /* (12-25: set where it is a mapping of physical memory) */
    b->lin = at;
    b->size = n << 12;
    b->kind = BK_PHYS;
    b->level = (u8)dctx->nlv;
    insert(b);
    *lin = at;
    return 0;
}

int phys_unmap(u32 lin)
{
    struct block *b;
    u32 i;
    if (lin < 0x110000)
        return 0;
    for (b = dctx->blocks; b && !(b->kind == BK_PHYS && lin >= b->lin && lin < b->lin + b->size); b = b->next) ;
    if (!b)
        return 0x8025;                          /* invalid linear address */
    for (i = 0; i < b->size >> 12; i++)
        mm_unmap(b->lin + (i << 12));
    unlink(b);
    kfree(b);
    return 0;
}

/* Host memory inside the context (the locked stack): committed now, freed
   with the context, out of every handle's reach. */
/* Kernel memory (whole pages) shown to the client read-only at lin, as a
   host block that 0501h's search skips; the frames stay the kernel's. */
int lin_alias(u32 lin, const void *kva, u32 size)
{
    struct block *b = kmalloc(sizeof *b);
    u32 i, n = pages_of(size);
    if (!b)
        return -1;
    for (i = 0; i < n; i++)
        if (mm_map(lin + (i << 12), mm_lookup((u32)kva + (i << 12)) & ~0xFFFu, MM_U | MM_MAPPED) != 0) {
            while (i--)
                mm_unmap(lin + (i << 12));
            kfree(b);
            return -1;
        }
    b->handle = 0;
    b->phys = 0;                                /* (12-25: set where it is a mapping of physical memory) */
    b->lin = lin;
    b->size = n << 12;
    b->kind = BK_HOST;
    b->level = 1;
    insert(b);
    return 0;
}

/* lin..+size inside the user region, and none of it the context's (no block there): place() would put it there. */
int lin_is_free(u32 lin, u32 size)
{
    return lin >= USER_BASE && lin + size <= USER_END && lin + size > lin && place(size, lin, 0) == lin;
}

/* (The shared toolkit, docs/v1/shared-toolkit-plan.md 2.2) A shared library's window at lin, GLOS_MOD_SIZE bytes
   (free, else 0x8012): from lin its code, the ncode frames at code[], read-only and not the context's
   (MM_U | MM_MAPPED: every context that maps the copy has the same frames, and release() leaves them); from
   lin + GLOS_MOD_PART its read-write part, rw pages of the context's own, backed when first touched and under
   its cap as any of its memory, the first ninit filled now from the copy's frames at init[] (its initialised
   data, the rest of the last page zero). One BK_HOST block for the whole window: place() never hands it out, no
   handle reaches it, and lin_free_all() frees its data and leaves the code. 0, or 0x8013 (no memory: the window
   as it was). */
int lin_shared(u32 lin, const u32 *code, u32 ncode, const u32 *init, u32 ninit, u32 rw)
{
    struct block *b;
    u32 i, d = lin + GLOS_MOD_PART, bad = 0;
    void *src;

    if (!lin_is_free(lin, GLOS_MOD_SIZE))
        return 0x8012;
    if (!(b = kmalloc(sizeof *b)) || reserve(d, 0, rw) != 0)
        goto none;
    for (i = 0; i < ninit && !bad; i++) {       /* (backed as the kernel touches them, lin_fault; none: ucopy fails) */
        src = kmap(init[i]);
        bad = ucopy((void *)(d + (i << 12)), src, 4096);
        kunmap(src);
    }
    for (i = 0; i < ncode && !bad; i++)
        bad = mm_map(lin + (i << 12), code[i], MM_U | MM_MAPPED) != 0;
    if (bad) {
        while (i--)
            mm_unmap(lin + (i << 12));
        release(d, 0, rw);
        goto none;
    }
    b->handle = 0;
    b->phys = 0;                                /* (12-25: set where it is a mapping of physical memory) */
    b->lin = lin;
    b->size = GLOS_MOD_SIZE;
    b->kind = BK_HOST;
    b->level = 1;
    insert(b);
    return 0;
none:
    kfree(b);
    return 0x8013;
}

int lin_host(u32 lin, u32 size)
{
    struct block *b = kmalloc(sizeof *b);
    if (!b)
        return -1;
    size = pages_of(size) << 12;
    if (commit(lin, 0, size >> 12) != 0) {
        kfree(b);
        return -1;
    }
    b->handle = 0;
    b->phys = 0;                                /* (12-25: set where it is a mapping of physical memory) */
    b->lin = lin;
    b->size = size;
    b->kind = BK_HOST;
    b->level = 1;
    insert(b);
    return 0;
}

/* 0506h/0507h ([DPMI1.0]): n pages of a block from byte off, one word each:
   bits 0-2 the type (0 uncommitted, 1 committed, 3 for 0507h: keep it),
   bit 3 writable, bit 4 with accessed (5) and dirty (6). GLOS commits at
   once, so a page is committed or not, and 0507h does it now. *done:
   pages handled, also on failure. */
int page_attr(u32 handle, u32 off, u32 n, u16 *attr, int set, u32 *done)
{
    struct block *b = by_handle(handle);
    u32 i;
    *done = 0;
    if (!b)
        return 0x8023;
    if ((off & 0xFFF) || off >= b->size || n > (b->size - off) >> 12)
        return 0x8025;                          /* invalid linear address */
    for (i = 0; i < n; i++, (*done)++) {
        u32 lin = b->lin + off + (i << 12), pte = mm_lookup(lin), type = attr[i] & 7;
        if (!set) {
            attr[i] = (pte & 1) ? (u16)(((pte & MM_MAPPED) ? 2 : 1) | ((pte & MM_W) ? 8 : 0) | 0x10
                                        | ((pte & 0x20) ? 0x20 : 0) | ((pte & 0x40) ? 0x40 : 0))
                    : (pte & MM_LAZY) ? (u16)(1 | 8 | 0x10) : 0;    /* (committed, as far as the client knows) */
            continue;
        }
        if (type == 2 || type > 3)
            return 0x8021;                      /* mapped pages: only 0508h/0509h make them */
        if (type == 0) {
            release(lin, 0, 1);
            continue;
        }
        if ((!(pte & 1) && (pte & MM_LAZY)) && type == 1 && !lin_fault(lin))
            return 0x8013;                      /* (committed now: then its attributes, as for any) */
        pte = mm_lookup(lin);
        if (!(pte & 1) || (type == 1 && (pte & MM_MAPPED))) {
            if (type == 3)
                continue;                       /* uncommitted, and stays so */
            release(lin, 0, 1);                 /* a mapping becomes memory of its own (I310508a) */
            if (commit(lin, 0, 1) != 0)
                return 0x8013;
            pte = mm_lookup(lin);
        }
        /* Accessed and dirty: as the client gives them (bit 4 says it does), or as they are. */
        mm_map(lin, pte & ~0xFFFu, MM_U | ((attr[i] & 8) ? MM_W : 0) | (pte & (MM_UC | MM_MAPPED))
                                       | ((attr[i] & 0x10) ? (u32)(attr[i] & 0x60) : (pte & 0x60)));
    }
    return 0;
}

/* 0508h/0509h ([DPMI1.0]): n pages of a block from byte off become the
   physical pages from phys (a device's, uncached; or conventional memory's,
   whose linear address is its physical one). What was committed there is
   freed; the pages are "mapped" (type 2) for 0506h. */
int page_map(u32 handle, u32 off, u32 n, u32 phys, int device)
{
    struct block *b = by_handle(handle);
    u32 i;
    if (!b)
        return 0x8023;
    if ((off & 0xFFF) || (phys & 0xFFF) || off >= b->size || !n || n > (b->size - off) >> 12)
        return 0x8025;
    if (!device && phys + (n << 12) > 0x110000)
        return 0x8025;                          /* 0509h: below 1 MB (and the HMA) only */
    if (dctx->machine) {                        /* a machine's client (N6d): its "physical" first MB is its own pages
                                                   (the frames its space has there), and it has no device above */
        for (i = 0; i < n; i++)
            if (phys + (i << 12) >= 0x100000 || !(mm_lookup(phys + (i << 12)) & 1))
                return 0x8025;
        for (i = 0; i < n; i++) {
            u32 lin = b->lin + off + (i << 12), pte = mm_lookup(phys + (i << 12));
            release(lin, 0, 1);
            if (mm_map(lin, pte & ~0xFFFu, (pte & MM_W) | MM_U | MM_MAPPED) != 0)
                return 0x8013;
        }
        return 0;
    }
    for (i = 0; i < n; i++) {
        u32 lin = b->lin + off + (i << 12);
        release(lin, 0, 1);
        if (mm_map(lin, phys + (i << 12), MM_W | MM_U | MM_MAPPED | (device ? mtrr_dev_flags(phys + (i << 12)) : 0)) != 0)
            return 0x8013;
    }
    return 0;
}
