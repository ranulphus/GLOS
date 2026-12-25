/* GLOS's XMS 3.0 server (supervisor.md §16), reached through the loader's
 * entry point (INT 2Fh 4310h under GLOS; an ARPL there traps here). Blocks
 * are contiguous runs of the kernel's frames, so a lock can hand out a
 * physical address. No XMS driver is under GLOS (GLOS.EXE's XMS mode, whose
 * driver's version, HMA and handles carried over, went with hosted mode's
 * end). UMBs are not provided.
 *
 * A native machine has an XMS of its own (N6d: xms_new, ndm.c): its handles over the same frames, its own HMA and
 * A20, handle 0's addresses its own memory (its host's low), what its handles hold capped by its profile. */
#include "glos/bootinfo.h"
#include "kprintf.h"
#include "mm.h"
#include "session.h"
#include "vm.h"
#include <string.h>

#define NHANDLES 64
#define RESERVE  256                            /* frames XMS leaves the kernel: 1 MB */

struct emb {
    u32 phys, kb;
    u8 used, locks;
};

struct xms {
    struct emb emb[NHANDLES];
    u8 hma_taken;                               /* 2: taken through GLOS (01h) */
    u8 a20_global;
    u32 a20_local;
    u32 cap_kb;                                 /* (a machine's: what its handles may hold, its program's
                                                   cap: xms_cap; 0 no cap. The system VM's: its session's) */
    struct xms_host h;                          /* (a machine's; h.low 0: the system VM's) */
    u8 bounce[PAGE_SIZE];                       /* (a machine's moves': its own, never another thread's; GLOS's
                                                   review) */
};

static struct xms sys;                          /* the system VM's */
struct xms *xms_sys(void) { return &sys; }      /* (12-25: DRAW CACHE's look at the system VM's locked blocks) */
static struct bootinfo *bi;
#define XMS_VER 0x0300                          /* (00h's AX, BX and DX) */
#define XMS_REV 0x0001
#define HMA_EXISTS 1
static u8 bounce[PAGE_SIZE];                    /* (phys_copy's: the system VM's thread alone, its XMS and INT 15h) */

void xms_init(struct bootinfo *b)
{
    bi = b;
    sys.a20_global = bi->a20_initial ? 1 : 0;
}

struct xms *xms_new(const struct xms_host *h, u32 cap_kb)
{
    struct xms *x = kmalloc(sizeof *x);

    if (!x)
        return 0;
    memset(x, 0, sizeof *x);
    x->h = *h;
    x->cap_kb = cap_kb;
    return x;
}

void xms_cap(struct xms *x, u32 cap_kb)
{
    if (x)
        x->cap_kb = cap_kb;
}

void xms_free(struct xms *x)
{
    u32 i;

    if (!x)
        return;
    for (i = 0; i < NHANDLES; i++)
        if (x->emb[i].used && x->emb[i].kb)
            pmm_free_run(x->emb[i].phys, (x->emb[i].kb + 3) / 4);
    kfree(x);
}

/* ---- physical memory */

int phys_owned(u32 base, u32 len)
{
    u32 end = base + len, i;
    if (!len)
        return 0;
    if (end < base)
        return 1;
    if (base < bi->kernel_phys + bi->kernel_total && end > bi->kernel_phys)
        return 1;
    for (i = 0; i < bi->n_ranges; i++) {
        u32 b = bi->range[i].base, e = b + bi->range[i].length;
        if (b < 0x110000)
            b = 0x110000;                       /* DOS's below there, and the HMA */
        if (bi->range[i].type == BI_MEM_FREE && base < e && end > b)
            return 1;
    }
    return 0;
}

static void phys_rw(u32 phys, u8 *buf, u32 len, int write)
{
    while (len) {
        u32 n = PAGE_SIZE - (phys & 0xFFF);
        u8 *p;
        if (n > len)
            n = len;
        p = kmap(phys);
        if (write)
            memcpy(p, buf, n);
        else
            memcpy(buf, p, n);
        kunmap(p);
        phys += n;
        buf += n;
        len -= n;
    }
}

int phys_copy(u32 dst, u32 src, u32 len)
{
    u32 n, off;
    if (dst + len < dst || src + len < src)
        return -1;
    if (dst > src && dst < src + len) {         /* overlapping upwards: from the end */
        while (len) {
            n = len > PAGE_SIZE ? PAGE_SIZE : len;
            len -= n;
            phys_rw(src + len, bounce, n, 0);
            phys_rw(dst + len, bounce, n, 1);
        }
        return 0;
    }
    for (off = 0; off < len; off += n) {
        n = len - off > PAGE_SIZE ? PAGE_SIZE : len - off;
        phys_rw(src + off, bounce, n, 0);
        phys_rw(dst + off, bounce, n, 1);
    }
    return 0;
}

/* ---- blocks */

/* (2026-12-25) A machine's block that its DPMI client still has mapped (0800h): 1. Freed or resized then, its frames
   could go to others while the client still writes them; refused as for a locked block (ABh) until it unmaps. */
static int still_mapped(const struct xms *x, const struct emb *e)
{
    return x->h.mapped && e->kb && x->h.mapped(x->h.ctx, e->phys, e->kb * 1024u);
}

/* (2026-12-25) phys..phys+size inside one of its locked blocks: 1. A machine's DPMI client may map that (0800h,
   ndm_lfb_ok), its own memory: a card's DMA ring, physically contiguous, as plain DOS gives it (HIMEMX's EMB, its
   lock's address, 0800h): DOS-GL's WARP rings when conventional memory is short (Car & Driver's). */
int xms_locked_has(const struct xms *x, u32 phys, u32 size)
{
    u32 i;
    for (i = 0; x && i < NHANDLES; i++) {
        const struct emb *e = &x->emb[i];
        if (e->used && e->locks && phys >= e->phys && phys + size >= phys
            && phys + size <= e->phys + e->kb * 1024u)
            return 1;
    }
    return 0;
}

u32 xms_held_kb(const struct xms *x)
{
    u32 i, kb = 0;
    for (i = 0; x && i < NHANDLES; i++)
        if (x->emb[i].used)
            kb += x->emb[i].kb;
    return kb;
}

/* (memory for DOS programs, 2026-12-08) A machine's: its program's cap (ndm.c, xms_cap); the system VM's: its
   session's while one runs (session.c), what DOS's resident programs hold counted in it. */
static u32 free_frames(const struct xms *x)
{
    u32 f = mm_avail_frames(), cap = x == &sys ? session_memory_kb() : x->cap_kb;   /* (the disk cache's frames
                                                   too: it gives them back) */
    f = f > RESERVE ? f - RESERVE : 0;
    if (cap) {                                  /* (no more than its cap) */
        u32 held = xms_held_kb(x), left = held < cap ? (cap - held) / 4 : 0;
        if (left < f)
            f = left;
    }
    return f;
}

static u32 largest_frames(const struct xms *x)
{
    u32 l = pmm_largest(), f = free_frames(x);
    return l < f ? l : f;
}

/* (MEM, the shell's: C1d) What XMS has handed out and what it has left, in KB. */
void xms_figures(u32 *used_kb, u32 *free_kb)
{
    *used_kb = xms_held_kb(&sys);
    *free_kb = free_frames(&sys) * 4;
}

static int handle(const struct xms *x, u32 h)
{
    return (h >= 1 && h <= NHANDLES && x->emb[h - 1].used) ? (int)h - 1 : -1;
}

static int alloc(struct xms *x, u32 kb, u32 *h)
{
    u32 n = (kb + 3) / 4, phys = 0;
    int i;
    for (i = 0; i < NHANDLES && x->emb[i].used; i++) ;
    if (i == NHANDLES)
        return 0xA1;
    if (n) {
        if (n > free_frames(x) || !(phys = pmm_alloc_run(n)))
            return 0xA0;
    }
    x->emb[i].phys = phys;
    x->emb[i].kb = kb;
    x->emb[i].used = 1;
    x->emb[i].locks = 0;
    *h = (u32)i + 1;
    return 0;
}

static int resize(struct xms *x, struct emb *e, u32 kb)
{
    u32 n_old = (e->kb + 3) / 4, n_new = (kb + 3) / 4, phys;
    if (e->locks)
        return 0xAB;
    if (n_new <= n_old) {
        if (n_old > n_new)
            pmm_free_run(e->phys + n_new * PAGE_SIZE, n_old - n_new);
        if (!n_new)
            e->phys = 0;
        e->kb = kb;
        return 0;
    }
    if (n_new - n_old > free_frames(x))
        return 0xA0;
    if (n_old && pmm_claim(e->phys + n_old * PAGE_SIZE, n_new - n_old) == 0) {
        e->kb = kb;
        return 0;
    }
    if (!(phys = pmm_alloc_run(n_new)))
        return 0xA0;
    if (n_old) {
        phys_copy(phys, e->phys, n_old * PAGE_SIZE);
        pmm_free_run(e->phys, n_old);
    }
    e->phys = phys;
    e->kb = kb;
    return 0;
}

/* Handle 0: the offset is a real-mode seg:off. */
static int where(const struct xms *x, u32 h, u32 off, u32 len, u32 *phys, int bad_h, int bad_off)
{
    int i;
    if (!h) {
        u32 lin = ((off >> 16) << 4) + (off & 0xFFFF);
        if (lin + len > 0x110000)
            return bad_off;
        *phys = lin;
        return 0;
    }
    if ((i = handle(x, h)) < 0)
        return bad_h;
    if (off > x->emb[i].kb * 1024u)
        return bad_off;
    if (len > x->emb[i].kb * 1024u - off)
        return 0xA7;                            /* as HIMEMX: the length runs past the end */
    *phys = x->emb[i].phys + off;
    return 0;
}

/* (a machine's: an end's bytes, physical, or its own memory for handle 0) */
static int rw(const struct xms *x, int low, u32 at, u8 *buf, u32 n, int write)
{
    if (low)
        return x->h.low(x->h.ctx, at, buf, n, write);
    phys_rw(at, buf, n, write);
    return 0;
}

static int machine_copy(struct xms *x, int dlow, u32 dst, int slow, u32 src, u32 len)
{
    u8 *bounce = x->bounce;
    u32 n, off;
    if (dlow == slow && dst > src && dst < src + len) {     /* overlapping upwards: from the end */
        while (len) {
            n = len > PAGE_SIZE ? PAGE_SIZE : len;
            len -= n;
            if (rw(x, slow, src + len, bounce, n, 0) || rw(x, dlow, dst + len, bounce, n, 1))
                return -1;
        }
        return 0;
    }
    for (off = 0; off < len; off += n) {
        n = len - off > PAGE_SIZE ? PAGE_SIZE : len - off;
        if (rw(x, slow, src + off, bounce, n, 0) || rw(x, dlow, dst + off, bounce, n, 1))
            return -1;
    }
    return 0;
}

/* (the move's 16 bytes: the system VM's memory, or a machine's) */
static u32 mrd(const struct xms *x, u32 lin, u32 n)
{
    u8 b[4] = { 0, 0, 0, 0 };
    if (!x->h.low)
        return n == 2 ? vm_rd16(lin) : vm_rd32(lin);
    x->h.low(x->h.ctx, lin, b, n, 0);
    return b[0] | (u32)b[1] << 8 | (u32)b[2] << 16 | (u32)b[3] << 24;
}

static int move(struct xms *x, u32 lin)
{
    u32 len = mrd(x, lin, 4), sh = mrd(x, lin + 4, 2), dh = mrd(x, lin + 10, 2), src, dst;
    int err;
    if (len & 1)
        return 0xA7;
    if ((err = where(x, sh, mrd(x, lin + 6, 4), len, &src, 0xA3, 0xA4)) != 0)
        return err;
    if ((err = where(x, dh, mrd(x, lin + 12, 4), len, &dst, 0xA5, 0xA6)) != 0)
        return err;
    if (x->h.low)
        return machine_copy(x, !dh, dst, !sh, src, len) ? 0xA7 : 0;
    return phys_copy(dst, src, len) ? 0xA7 : 0;
}

static void a20_update(const struct xms *x)
{
    if (x->h.low)
        x->h.a20_set(x->h.ctx, x->a20_global || x->a20_local);
    else
        vm_set_a20(x->a20_global || x->a20_local);
}

static int a20_on(const struct xms *x) { return x->h.low ? x->h.a20_get(x->h.ctx) : vm.a20; }

static int free_handles(const struct xms *x)
{
    int i, n = 0;
    for (i = 0; i < NHANDLES; i++)
        n += !x->emb[i].used;
    return n;
}

/* ---- the entry point: AH = function */

void xms_call(struct trapframe *tf) { xms_call_in(&sys, tf); }

void xms_call_in(struct xms *x, struct trapframe *tf)
{
    u8 fn = (u8)(tf->eax >> 8);
    int err = 0, i;
    u32 h = 0, kb;

    switch (fn) {
    case 0x00:
        SET16(tf->eax, XMS_VER);
        SET16(tf->ebx, XMS_REV);
        SET16(tf->edx, HMA_EXISTS);
        return;
    case 0x01:
        err = x->hma_taken ? 0x91 : 0;          /* (90h, no HMA, is never the answer: HMA_EXISTS) */
        if (!err)
            x->hma_taken = 2;
        break;
    case 0x02:
        if (x->hma_taken == 2)
            x->hma_taken = 0;
        else
            err = 0x93;
        break;
    case 0x03: x->a20_global = 1; a20_update(x); break;
    case 0x04: x->a20_global = 0; a20_update(x); err = a20_on(x) ? 0x94 : 0; break;
    case 0x05: x->a20_local++; a20_update(x); break;
    case 0x06:
        if (x->a20_local)
            x->a20_local--;
        a20_update(x);
        err = a20_on(x) ? 0x94 : 0;
        break;
    case 0x07:
        SET16(tf->eax, a20_on(x));
        SETLO(tf->ebx, 0);
        return;
    case 0x08:
        kb = largest_frames(x) * 4;
        SET16(tf->eax, kb > 0xFFFF ? 0xFFFF : kb);
        kb = free_frames(x) * 4;
        SET16(tf->edx, kb > 0xFFFF ? 0xFFFF : kb);
        SETLO(tf->ebx, kb ? 0 : 0xA0);
        return;
    case 0x88:
        tf->eax = largest_frames(x) * 4;
        tf->edx = free_frames(x) * 4;
        tf->ecx = 0xFFFFFFFFu;
        SETLO(tf->ebx, tf->edx ? 0 : 0xA0);
        return;
    case 0x09:
    case 0x89:
        err = alloc(x, fn == 0x09 ? (tf->edx & 0xFFFF) : tf->edx, &h);
        if (!err)
            SET16(tf->edx, h);
        break;
    case 0x0A:
        if ((i = handle(x, tf->edx & 0xFFFF)) < 0)
            err = 0xA2;
        else if (x->emb[i].locks || still_mapped(x, &x->emb[i]))
            err = 0xAB;                         /* (locked, or still mapped by its client: as locked, 12-25) */
        else {
            if (x->emb[i].kb)
                pmm_free_run(x->emb[i].phys, (x->emb[i].kb + 3) / 4);
            x->emb[i].used = 0;
        }
        break;
    case 0x0B:
        err = move(x, vm_lin(tf->v86_ds, tf->esi));
        break;
    case 0x0C:
        if ((i = handle(x, tf->edx & 0xFFFF)) < 0)
            err = 0xA2;
        else if (x->emb[i].locks == 0xFF)
            err = 0xAC;
        else {
            x->emb[i].locks++;
            SET16(tf->edx, x->emb[i].phys >> 16);
            SET16(tf->ebx, x->emb[i].phys);
            SET16(tf->eax, 1);
            return;
        }
        break;
    case 0x0D:
        if ((i = handle(x, tf->edx & 0xFFFF)) < 0)
            err = 0xA2;
        else if (!x->emb[i].locks)
            err = 0xAA;
        else
            x->emb[i].locks--;
        break;
    case 0x0E:
    case 0x8E:
        if ((i = handle(x, tf->edx & 0xFFFF)) < 0) {
            err = 0xA2;
            break;
        }
        SETHI(tf->ebx, x->emb[i].locks);
        if (fn == 0x0E) {
            SETLO(tf->ebx, free_handles(x));
            SET16(tf->edx, x->emb[i].kb > 0xFFFF ? 0xFFFF : x->emb[i].kb);
        } else {
            SET16(tf->ecx, free_handles(x));
            tf->edx = x->emb[i].kb;
        }
        break;
    case 0x0F:
    case 0x8F:
        if ((i = handle(x, tf->edx & 0xFFFF)) < 0)
            err = 0xA2;
        else if (still_mapped(x, &x->emb[i]))
            err = 0xAB;                         /* (still mapped by its client: its frames stay where they are) */
        else
            err = resize(x, &x->emb[i], fn == 0x0F ? (tf->ebx & 0xFFFF) : tf->ebx);
        break;
    default:                                    /* 10h-12h (UMBs) and the rest */
        err = 0x80;
    }
    if (err) {
        SET16(tf->eax, 0);
        SETLO(tf->ebx, err);
    } else {
        SET16(tf->eax, 1);
    }
}
