/* VDS 1.0 of GLOS's own (the Virtual DMA Specification's INT 4Bh, AH=81h) for its native machines
 * (docs/v1/native-dos.md, "VDS"). A machine's memory is frames of its own (kernel/vm/ndm.c), so a segment shifted
 * left by four is not where a bus master finds that memory: a program that gives a card an address of its memory
 * asks here for the real one. Plain C over callbacks so that tests/host/vds_test.c runs it: the machine's frames
 * (phys), its bytes (at), buffers of GLOS's (buf_alloc, buf_free, buf_at).
 *
 * Answered (AX): 8102h (the version), 8103h and 8104h (a region locked: its physical address, or a buffer standing
 * in for it; unlocked), 8105h and 8106h (scatter/gather: its runs, or its pages' entries), 8107h and 8108h (a buffer
 * asked for, given back), 8109h and 810Ah (copies into and out of one), 810Bh and 810Ch (a channel's translation
 * off and on: only counted, a machine's DMA controller being GLOS's own, which takes an address below 1 MB as the
 * machine's memory and one above as a physical address VDS gave: kernel/vm/ndm.c's sb_dma, vds_buf_has). Any other
 * 81xxh: 0Fh. Reserved bits in DX are ignored (no 10h), as a program that leaves them set worked under the managers
 * it was written for.
 *
 * Locks are remembered: at a machine's end vds_end names the regions still locked and the buffers still held, whose
 * frames are kept from the free pool for good, a card perhaps still writing there. An unlock that matches no lock
 * (a DDS changed between the two calls) is answered as done. */
#ifndef K_VM_VDS_H
#define K_VM_VDS_H

#define VDS_LOCKS   128                 /* regions locked at once (2026-12-16, 32 before: DOS-GL's Radeons lock their
                                           ring and T&L area a 4 KB page a lock for the GART, 82 for 328 KB; a
                                           machine's struct ndm is kmalloc'd, 16 bytes a slot) */
#define VDS_BUFS    4                   /* buffers held at once (IDs 1 to 4) */
#define VDS_BUF_MAX 65536ul             /* a buffer's size at most: 8102h's SI:DI */
#define VDS_NONE    0xFFFFFFFFul        /* (phys: no memory of the machine's own there) */
#define VDS_PRODUCT 0x474Cu             /* 8102h's BX: "GL" */

struct vds_ops {
    void *ctx;
    /* the physical address of the machine's byte at lin, or VDS_NONE: not a writable page of its own (above 1 MB,
       a page the PC's or nobody's, its read-only BIOS page) */
    unsigned long (*phys)(void *ctx, unsigned long lin);
    /* its byte at lin, valid to the next 4 KB boundary; 0 where it has none (at and above 1 MB) */
    unsigned char *(*at)(void *ctx, unsigned long lin);
    /* a buffer: `pages` contiguous frames, zeroed, not across a multiple of `align` bytes (0: anywhere); its
       physical address, 0 when there is none */
    unsigned long (*buf_alloc)(void *ctx, unsigned pages, unsigned long align);
    void (*buf_free)(void *ctx, unsigned long phys, unsigned pages);
    /* a buffer's byte at phys, valid to the next 4 KB boundary, until buf_done */
    unsigned char *(*buf_at)(void *ctx, unsigned long phys);
    /* buf_at's pointer no longer used (0: nothing to do; GLOS's kunmap, 2026-12-12) */
    void (*buf_done)(void *ctx, unsigned char *p);
};

/* The caller's registers: in, then out. cf set: AL is the error (01h-0Fh as the specification has them). */
struct vds_regs {
    unsigned short ax, bx, cx, dx, si, di, es;
    int cf, zf;
};

struct vds_lock {
    unsigned long lin, size;            /* (used 0: free) */
    unsigned short buf;                 /* the buffer standing in for it, by ID; 0: the region itself */
    int used;
};

struct vds_buf {
    unsigned long phys, size;           /* (size as asked; pages as taken) */
    unsigned pages;
    int used;
};

struct vds {
    struct vds_ops ops;
    struct vds_lock lock[VDS_LOCKS];
    struct vds_buf buf[VDS_BUFS];       /* ID n + 1 */
    unsigned char off[8];               /* 810Bh's counts, by channel */
};

void vds_init(struct vds *v, const struct vds_ops *ops);
void vds_call(struct vds *v, struct vds_regs *r);
/* Whether phys is in a buffer held (a DMA controller's address: the buffer's bytes are the transfer's) */
int vds_buf_has(const struct vds *v, unsigned long phys);
/* The machine's end. held(ctx, lin, size) for each region still locked on its own memory (the caller keeps those
   frames); buffers still held are forgotten, not given back (their frames kept for good too). The regions still
   locked, counted; *bufs the buffers kept and *kept their bytes. Every buffer no longer held was given back already. */
unsigned vds_end(struct vds *v, void (*held)(void *ctx, unsigned long lin, unsigned long size), unsigned *bufs,
                 unsigned long *kept);

#endif
