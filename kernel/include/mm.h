/* Physical frames, the kernel's address space and its heap (supervisor.md §4, §5). */
#ifndef K_MM_H
#define K_MM_H
#include "types.h"

struct bootinfo;

#define KMAP_BASE   0xDFC00000u         /* 1024 one-page windows onto any frame */
#define HEAP_BASE   0xC8C00000u         /* kmalloc's region, grown a page at a time (C0400000h until 2026-12-25: the
                                           image's second page table has that slot now, KERNEL_PDE + 1; here after the
                                           native machines' 16 MB) */
#define HEAP_MAX    0x00400000u
#define DMA_BASE    0xC0800000u         /* dma_alloc's region: 4 MB at most */
#define FB_BASE     0xC0C00000u         /* mm_fb_map's region: the screen's framebuffer */
#define FB_MAX      0x01400000u         /* 20 MB, to WIN_BASE: 2560x1600 at 32 bits is 16 (display modes M1; 8 MB
                                           before: 1920x1080 at 32 bits is 8.3) */
#define WIN_BASE    0xC2000000u         /* mm_win_alloc's region: windows' pixels */
#define WIN_MAX     0x02000000u         /* 32 MB of addresses (32 KB of page tables, there from the start) */
#define DEV_BASE    0xC4000000u         /* mm_dev_map's region: devices' registers and memory (the Matrox card's) */
#define DEV_MAX     0x02800000u         /* 40 MB: a G450's 32 MB and its registers */
#define CACHE_BASE  0xC6800000u         /* mm_cache_map's: the disk cache's tables (after DEV_BASE's 40 MB) */
#define CACHE_MAX   0x01000000u         /* 16 MB of addresses: 20 bytes a frame, for up to 3 GB */
#define VMLOW_BASE  0xC7800000u         /* the system VM's first 4 MB (PDE 0's table, kpt_low) as the kernel reaches
                                           it from every address space: vm_ptr's (a native machine's own first MB
                                           is at 0 while its thread runs: docs/v1/native-dos.md) */
#define NDM_BASE    0xC7C00000u         /* native machines' memory as the kernel reaches it from every address space:
                                           NDM_SLOTS of 1 MB (mm_ndm_map), four to a page table */
#define NDM_SLOTS   16u                 /* (machines at once: N6a; 4 before) */
#define RECURSIVE   0xFFC00000u         /* PDE 1023 maps the page directory itself */

void mm_init(struct bootinfo *bi);
u32 mm_cr3(void);                       /* the kernel's page directory (physical) */
int mm_guard_test(void);                 /* (glos fault: the frame guards, tried) */
void mm_fault_note(u32 lin);            /* (a kernel page fault's panic: what the tables held for lin) */
u32 kernel_phys(const void *p);         /* physical address of a kernel image/bss address */

u32 pmm_alloc(void);                    /* a free frame, 0 when none */
void pmm_free(u32 phys);
u32 pmm_free_frames(void);
u32 mm_avail_frames(void);              /* free, and the disk cache's to give back: what can be had */
u32 pmm_frames(void);                   /* one past the highest frame of RAM (the bitmap's own size since the memory diet) */
u32 pmm_alloc_high(u32 keep);           /* the disk cache's: the highest free frame while more than keep are free */
void *mm_cache_map(u32 off, u32 bytes);  /* the disk cache's tables at CACHE_BASE + off; NULL if no room */
u32 pmm_total_frames(void);             /* frames the loader gave GLOS */
u32 kheap_bytes(void);                  /* the heap's size now */
u32 kheap_live_bytes(void);             /* (12-25) the kernel heap's bytes in use (kheap_bytes: its extent) */
u32 kernel_bytes(void);                 /* the image and its bss */

u32 pmm_alloc_run(u32 n);                /* the kernel's frames: n contiguous, 0 if none */
int pmm_claim(u32 phys, u32 n);
void pmm_free_run(u32 phys, u32 n);
u32 pmm_largest(void);

void mm_vm_init(int a20);               /* 0-10FFFFh user-accessible for V86 mode */
void mm_set_a20(int on);                /* 100000h-10FFFFh: the HMA, or wrapped onto 0-FFFFh */

/* DPMI address spaces (the current one is changed through its recursive slot). */
#define MM_W 2u                         /* writable */
#define MM_U 4u                         /* user (ring 3) */
#define MM_UC 0x18u                     /* uncached (PCD, PWT): device memory */
#define MM_MAPPED 0x200u                /* (an AVL bit) not a frame of ours: 0508h/0509h mappings */
#define MM_LENT 0x400u                  /* (an AVL bit, N6g.6c) a frame the system VM lent a machine (its WC rings below
                                           640 KB): never freed with the machine's, given back to the system VM's DOS */
#define MM_LAZY 0x800u                  /* (an AVL bit, in a not-present PTE) memory to back when first touched */
u32 mm_space_new(void);                 /* a page directory with the kernel's PDEs; 0 without memory */
void mm_space_free(u32 pd_phys);        /* not the current one: its page tables and itself */
void mm_space_enter(u32 pd_phys);       /* CR3; 0: the kernel's own */
/* A native machine's frames (n, at most 256) at its kernel window, slot's: the window; and taken away. */
u8 *mm_ndm_map(u32 slot, const u32 *frames, u32 n);
void mm_ndm_unmap(u32 slot);
void mm_ndm_cache(u32 slot, u32 page, u32 cache);       /* a page of its window: PCD/PWT as given (N6g.6c) */
void mm_ndm_frame(u32 slot, u32 page, u32 frame);       /* ... its frame another (N6g.6c's lent frames) */
u32 mm_space_new_low(u32 *frames, u32 n);       /* a native machine's: PDE 0 its own table over n fresh zeroed
                                                   frames from 0 (into frames[]); 0 without memory */
void mm_space_free_low(u32 pd_phys);    /* ... and freed (not while loaded) */
u32 mm_space_new_beside(u32 machine_pd);        /* a DPMI context's in a native machine: PDE 0 the machine's (N6d) */
int mm_map(u32 lin, u32 phys, u32 flags);       /* one page in the current space; -1 without memory */
u32 mm_unmap(u32 lin);                  /* the frame that was there, or 0 */
u32 mm_lookup(u32 lin);                 /* the PTE, 0 if none */
int mm_space_set(u32 pd_phys, u32 lin, u32 pte);       /* a page's entry in any space; -1 without a page table */
u32 mm_space_get(u32 pd_phys, u32 lin);         /* ... read; 0 without one */
int mm_lazy(u32 lin);                   /* not present, MM_LAZY | W | U: backed on the first touch; -1 without memory */
void *mm_tramp_page(u32 lin, u8 fill);  /* a ring-3 read-only page in PDE 0's table, filled with fill */

/* A frame mapped into the kernel's kmap window (1024 pages), any thread or interrupt time. Its page is held until
   its kunmap: no other kmap takes it meanwhile, however long its holder is preempted (2026-12-12: before, the
   window was a ring, kmap_next++ unguarded, so a holder's page could be another's after 1024 more kmaps or at
   once; a machine's start clearing its memory lost its page to a glos shot's and a switch's kmaps, and faulted).
   Every kmap has its kunmap: the window full is a panic naming the kmap that found it so. */
void *kmap(u32 phys);
void kunmap(void *p);
void mm_kmap_figures(u32 *held, u32 *peak);     /* the window's pages held now, the most ever (glos mem) */

void *dma_alloc(u32 frames, u32 *phys); /* contiguous, zeroed, mapped for good: a device's own memory; 0 if none */
u32 mm_dma_used(void);                  /* the DMA window's pages handed out (of 1024) */
void *mm_win_alloc(u32 bytes);          /* a window's pixels: whole pages at WIN_BASE, zeroed; NULL if none */
void mm_win_free(void *mem, u32 bytes);
void *mm_win_sparse(u32 bytes);         /* whole pages at WIN_BASE, all on one zeroed read-only frame; NULL if none */
int mm_win_back(void *mem, u32 bytes);  /* ... those of mem..+bytes given zeroed frames of their own; -1 without memory */
void mm_win_free_sparse(void *mem, u32 bytes);
u32 mm_win_frame(const void *p);        /* the frame behind a page of them */
void mm_low_page(u32 lin, u32 frame);   /* a page of the first MB: the frame's (in every space), or its own (0) */
void mm_vga_hide(int on);                /* A0000h-BFFFFh: a spare frame's (1), the VGA's again (0), or not
                                           present (2: a console job's, whose touch makes it full-screen) */
void *mm_fb_map(u32 phys, u32 bytes);   /* a framebuffer's memory at FB_BASE (in place of the last); 0 if too big */
void *mm_dev_map(u32 phys, u32 bytes);  /* a device's physical range, uncached, at DEV_BASE for good; 0 if no room */
void mm_dev_unmap(void *p, u32 bytes);

void *kmalloc(size_t n);
void kfree(void *p);

/* The heap allocator itself, independent of paging (tests/host/kmalloc_test.c). */
struct heap {
    u8 *base;
    u32 size;                           /* bytes in use by blocks, from base */
    u32 max;
    int (*grow)(struct heap *h, u32 new_size);  /* make base..base+new_size usable; 0 on success */
};
void *heap_alloc(struct heap *h, size_t n);
void heap_free(struct heap *h, void *p);
int heap_has(struct heap *h, size_t n); /* 1: a free block takes n bytes without the heap growing */
int heap_check(struct heap *h);         /* 0 when the block list is consistent */
u32 heap_live(struct heap *h);          /* (12-25) the bytes its blocks in use hold (h->size: the extent) */

/* The frame bitmap itself (tests/host/pmm_test.c). */
struct pmm {
    u32 *bits;                          /* 1 = used */
    u32 frames;
    u32 free;
    u32 next;
    u32 top;                            /* one past the highest frame ever made free (the RAM's end) */
};
void pmm_setup(struct pmm *p, u32 *bits, u32 frames);
void pmm_add_free(struct pmm *p, u32 base, u32 length);
u32 pmm_window_from(const struct pmm *p, u32 n, int (*also)(u32 frame, void *arg), void *arg, u32 from);
void pmm_reserve(struct pmm *p, u32 base, u32 length);
u32 pmm_take(struct pmm *p);
void pmm_give(struct pmm *p, u32 phys);
u32 pmm_take_run(struct pmm *p, u32 n);         /* n contiguous frames, lowest first; 0 if none */
int pmm_take_at(struct pmm *p, u32 phys, u32 n);        /* exactly these frames if all free; 0 or -1 */
void pmm_give_run(struct pmm *p, u32 phys, u32 n);
u32 pmm_largest_run(const struct pmm *p);       /* in frames */
u32 pmm_take_high(struct pmm *p);               /* the highest free frame (the disk cache's), 0 if none */
u32 pmm_window(const struct pmm *p, u32 n, int (*also)(u32 frame, void *arg), void *arg);
                                                /* the lowest n frames free or also(): the first, or FFFFFFFFh */
u32 pmm_longest(const struct pmm *p, int (*also)(u32 frame, void *arg), void *arg);  /* the longest such run */

#endif
