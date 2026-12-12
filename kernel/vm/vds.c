/* VDS 1.0 of GLOS's own for its native machines: vds.h says what is answered and how. The DDS (and the EDDS) is the
 * caller's at ES:DI; its region is SEGMENT:OFFSET (OFFSET 32 bits), real-mode addresses, as a V86 caller's and a DPMI
 * client's simulated INT 4Bh give it. */
#include <string.h>

#include "vds.h"

#define LIN(seg, off) ((((unsigned long)(seg)) << 4) + (unsigned long)(off))
#define PAGE 4096ul

static unsigned long get32(const unsigned char *p)
{
    return (unsigned long)p[0] | (unsigned long)p[1] << 8 | (unsigned long)p[2] << 16 | (unsigned long)p[3] << 24;
}
static unsigned get16(const unsigned char *p) { return (unsigned)p[0] | (unsigned)p[1] << 8; }
static void put32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)v, p[1] = (unsigned char)(v >> 8), p[2] = (unsigned char)(v >> 16), p[3] = (unsigned char)(v >> 24);
}
static void put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v, p[1] = (unsigned char)(v >> 8); }

static void ok(struct vds_regs *r) { r->cf = 0; }
static void fail(struct vds_regs *r, unsigned code)
{
    r->ax = (unsigned short)((r->ax & 0xFF00u) | (code & 0xFFu));
    r->cf = 1;
}

/* n of the machine's bytes from lin, read or written (a DDS, a copy); -1 where it has none */
static int mem_io(struct vds *v, unsigned long lin, unsigned char *buf, unsigned long n, int write)
{
    while (n) {
        unsigned long k = PAGE - (lin & (PAGE - 1));
        unsigned char *p = v->ops.at(v->ops.ctx, lin);

        if (k > n)
            k = n;
        if (!p)
            return -1;
        if (write)
            memcpy(p, buf, k);
        else
            memcpy(buf, p, k);
        lin += k, buf += k, n -= k;
    }
    return 0;
}

/* n bytes between the machine's memory at lin and a buffer's at phys: into the buffer (in) or out of it; -1 where
   the machine has no memory */
static int copy(struct vds *v, unsigned long lin, unsigned long phys, unsigned long n, int in)
{
    while (n) {
        unsigned long a = PAGE - (lin & (PAGE - 1)), b = PAGE - (phys & (PAGE - 1)), k = n;
        unsigned char *p = v->ops.at(v->ops.ctx, lin), *q;

        if (a < k)
            k = a;
        if (b < k)
            k = b;
        if (!p)
            return -1;
        q = v->ops.buf_at(v->ops.ctx, phys);
        if (in)
            memcpy(q, p, k);
        else
            memcpy(p, q, k);
        if (v->ops.buf_done)
            v->ops.buf_done(v->ops.ctx, q);
        lin += k, phys += k, n -= k;
    }
    return 0;
}

/* Whether every page of [lin, lin + n) is the machine's own (n 0: lin's) */
static int whole(struct vds *v, unsigned long lin, unsigned long n)
{
    unsigned long at = lin, end = lin + (n ? n : 1);

    if (end < lin)
        return 0;
    while (at < end) {
        if (v->ops.phys(v->ops.ctx, at) == VDS_NONE)
            return 0;
        at = (at & ~(PAGE - 1)) + PAGE;
    }
    return 1;
}

/* The bytes from lin on (n at most) physically one after another, *p0 the first's address (lin's page the machine's
   own: whole() asked first) */
static unsigned long contiguous(struct vds *v, unsigned long lin, unsigned long n, unsigned long *p0)
{
    unsigned long got = PAGE - (lin & (PAGE - 1));

    *p0 = v->ops.phys(v->ops.ctx, lin);
    while (got < n && v->ops.phys(v->ops.ctx, lin + got) == *p0 + got)
        got += PAGE;
    return got < n ? got : n;
}

/* (bytes from p0 to the next multiple of b, or n if fewer) */
static unsigned long before_boundary(unsigned long p0, unsigned long n, unsigned long b)
{
    unsigned long room = b ? b - p0 % b : n;

    return room < n ? room : n;
}

static struct vds_lock *lock_slot(struct vds *v)
{
    int i;

    for (i = 0; i < VDS_LOCKS; i++)
        if (!v->lock[i].used)
            return &v->lock[i];
    return 0;
}

/* (an unlock's lock: lin and size the same, else lin and the buffer; 0 if none matches) */
static struct vds_lock *lock_of(struct vds *v, unsigned long lin, unsigned long size, unsigned buf)
{
    int i;

    for (i = 0; i < VDS_LOCKS; i++)
        if (v->lock[i].used && v->lock[i].lin == lin && v->lock[i].size == size && v->lock[i].buf == buf)
            return &v->lock[i];
    for (i = 0; i < VDS_LOCKS; i++)
        if (v->lock[i].used && v->lock[i].lin == lin && v->lock[i].buf == buf)
            return &v->lock[i];
    return 0;
}

/* A buffer of size bytes (not across a multiple of align): its ID, 0 when none */
static unsigned buf_take(struct vds *v, unsigned long size, unsigned long align)
{
    unsigned pages = (unsigned)((size + PAGE - 1) / PAGE);
    unsigned long phys;
    int i;

    if (!pages)
        pages = 1;
    for (i = 0; i < VDS_BUFS && v->buf[i].used; i++)
        ;
    if (i == VDS_BUFS || !(phys = v->ops.buf_alloc(v->ops.ctx, pages, align)))
        return 0;
    v->buf[i].phys = phys, v->buf[i].size = size, v->buf[i].pages = pages, v->buf[i].used = 1;
    return (unsigned)i + 1;
}

static struct vds_buf *buf_of(struct vds *v, unsigned id)
{
    return id >= 1 && id <= VDS_BUFS && v->buf[id - 1].used ? &v->buf[id - 1] : 0;
}

/* (given back, with every lock it stood in for) */
static void buf_give(struct vds *v, unsigned id)
{
    struct vds_buf *b = &v->buf[id - 1];
    int i;

    v->ops.buf_free(v->ops.ctx, b->phys, b->pages);
    b->used = 0;
    for (i = 0; i < VDS_LOCKS; i++)
        if (v->lock[i].used && v->lock[i].buf == id)
            v->lock[i].used = 0;
}

/* 8103h: a region locked. Contiguous (and not across the boundary DX bit 4 or 5 asks for): its own address. Else,
   but for DX bit 2, a buffer stands in for it (bit 1: the region copied in). Failing, the DDS's size is the bytes
   from its start that would have done. */
static void lock(struct vds *v, struct vds_regs *r)
{
    unsigned long d = LIN(r->es, r->di), size, lin, p0, run, b, most;
    unsigned char dds[16];
    struct vds_lock *l = 0;
    unsigned id;

    if (mem_io(v, d, dds, 16, 0))
        return fail(r, 0x07);
    size = get32(dds), lin = LIN(get16(dds + 8), get32(dds + 4));
    if (!whole(v, lin, size))
        return fail(r, 0x07);
    b = (r->dx & 0x20) ? 0x20000ul : (r->dx & 0x10) ? 0x10000ul : 0;
    run = contiguous(v, lin, size, &p0);
    most = before_boundary(p0, run, b);
    if (!size || most == size) {
        if (size && !(l = lock_slot(v)))
            return fail(r, 0x03);
        if (size)
            l->lin = lin, l->size = size, l->buf = 0, l->used = 1;
        put32(dds + 12, p0), put16(dds + 10, 0);
        mem_io(v, d, dds, 16, 1);
        return ok(r);
    }
    if ((r->dx & 0x04) || size > VDS_BUF_MAX || !(l = lock_slot(v))) {
        put32(dds, most);
        mem_io(v, d, dds, 16, 1);
        return fail(r, (r->dx & 0x04) ? (run < size ? 0x01 : 0x02) : size > VDS_BUF_MAX ? 0x05 : 0x03);
    }
    if (!(id = buf_take(v, size, b)))
        return fail(r, 0x04);
    if (r->dx & 0x02)
        copy(v, lin, v->buf[id - 1].phys, size, 1);
    l->lin = lin, l->size = size, l->buf = (unsigned short)id, l->used = 1;
    put32(dds + 12, v->buf[id - 1].phys), put16(dds + 10, id);
    mem_io(v, d, dds, 16, 1);
    ok(r);
}

/* 8104h: unlocked; a buffer that stood in for the region given back (DX bit 1: copied out first) */
static void unlock(struct vds *v, struct vds_regs *r)
{
    unsigned long d = LIN(r->es, r->di), size, lin, n;
    unsigned char dds[16];
    struct vds_lock *l;
    struct vds_buf *b;
    unsigned id;

    if (mem_io(v, d, dds, 16, 0))
        return fail(r, 0x07);
    size = get32(dds), lin = LIN(get16(dds + 8), get32(dds + 4)), id = get16(dds + 10);
    if (id) {
        if (!(b = buf_of(v, id)))
            return fail(r, 0x0A);
        n = size < b->size ? size : b->size;
        if ((r->dx & 0x02) && (!whole(v, lin, n) || copy(v, lin, b->phys, n, 0)))
            return fail(r, 0x07);
        buf_give(v, id);
        return ok(r);
    }
    if ((l = lock_of(v, lin, size, 0)) != 0)
        l->used = 0;
    ok(r);
}

/* 8105h: scatter/gather. DX bit 6: an entry for each page (its frame, bit 0 present; BX the region's offset in its
   first page), bit 7 with it: a page not its own gets 0 rather than failing; else its runs (address, size). Too few
   entries: 09h, the EDDS's count of entries used the number needed, its size the bytes the entries there were would
   have described. */
static void sg_lock(struct vds *v, struct vds_regs *r)
{
    unsigned long d = LIN(r->es, r->di), size, lin, at, left, rp = 0, rl = 0, fits = 0;
    unsigned char e[16], ent[8];
    unsigned avail, need = 0, pass;
    int pages = (r->dx & 0x40) != 0, zero = pages && (r->dx & 0x80);
    struct vds_lock *l = 0;

    if (mem_io(v, d, e, 16, 0))
        return fail(r, 0x07);
    size = get32(e), lin = LIN(get16(e + 8), get32(e + 4)), avail = get16(e + 12);
    if (lin + size < lin)
        return fail(r, 0x07);
    if (!zero && !whole(v, lin, size))
        return fail(r, 0x07);
    if (size && !(l = lock_slot(v)))
        return fail(r, 0x03);
    /* (pass 0: counted; pass 1: written, when they fit) */
    for (pass = 0; pass < 2; pass++) {
        unsigned n = 0;

        at = lin, left = size;
        while (left) {
            unsigned long k = PAGE - (at & (PAGE - 1)), p = v->ops.phys(v->ops.ctx, at);

            if (k > left)
                k = left;
            if (pages) {
                if (pass)
                    put32(ent, p == VDS_NONE ? 0 : (p & ~(PAGE - 1)) | 1), mem_io(v, d + 16 + 4ul * n, ent, 4, 1);
                else if (n < avail)
                    fits += k;
                n++;
            } else if (n && p == rp + rl) {
                rl += k;
                if (!pass && n <= avail)
                    fits += k;
            } else {
                if (pass && n)
                    put32(ent, rp), put32(ent + 4, rl), mem_io(v, d + 16 + 8ul * (n - 1), ent, 8, 1);
                n++, rp = p, rl = k;
                if (!pass && n <= avail)
                    fits += k;
            }
            at += k, left -= k;
        }
        if (pass && !pages && n)
            put32(ent, rp), put32(ent + 4, rl), mem_io(v, d + 16 + 8ul * (n - 1), ent, 8, 1);
        need = n;
        if (!pass && need > avail) {
            put16(e + 14, need), put32(e, fits);
            mem_io(v, d, e, 16, 1);
            return fail(r, 0x09);
        }
    }
    put16(e + 14, need);
    mem_io(v, d, e, 16, 1);
    if (pages)
        r->bx = (unsigned short)(lin & (PAGE - 1));
    if (l)
        l->lin = lin, l->size = size, l->buf = 0, l->used = 1;
    ok(r);
}

static void sg_unlock(struct vds *v, struct vds_regs *r)
{
    unsigned char e[16];
    struct vds_lock *l;

    if (mem_io(v, LIN(r->es, r->di), e, 16, 0))
        return fail(r, 0x07);
    if ((l = lock_of(v, LIN(get16(e + 8), get32(e + 4)), get32(e), 0)) != 0)
        l->used = 0;
    ok(r);
}

/* 8107h: a buffer of the DDS's size (DX bit 1: its region copied in) */
static void buf_request(struct vds *v, struct vds_regs *r)
{
    unsigned long d = LIN(r->es, r->di), size, lin;
    unsigned char dds[16];
    unsigned id;

    if (mem_io(v, d, dds, 16, 0))
        return fail(r, 0x07);
    size = get32(dds), lin = LIN(get16(dds + 8), get32(dds + 4));
    if (size > VDS_BUF_MAX)
        return fail(r, 0x05);
    if ((r->dx & 0x02) && !whole(v, lin, size))
        return fail(r, 0x07);
    if (!(id = buf_take(v, size, 0)))
        return fail(r, 0x04);
    if (r->dx & 0x02)
        copy(v, lin, v->buf[id - 1].phys, size, 1);
    put32(dds + 12, v->buf[id - 1].phys), put16(dds + 10, id);
    mem_io(v, d, dds, 16, 1);
    ok(r);
}

/* 8108h: a buffer given back (DX bit 1: copied out to the DDS's region first) */
static void buf_release(struct vds *v, struct vds_regs *r)
{
    unsigned long size, lin, n;
    unsigned char dds[16];
    struct vds_buf *b;
    unsigned id;

    if (mem_io(v, LIN(r->es, r->di), dds, 16, 0))
        return fail(r, 0x07);
    size = get32(dds), lin = LIN(get16(dds + 8), get32(dds + 4)), id = get16(dds + 10);
    if (!(b = buf_of(v, id)))
        return fail(r, 0x0A);
    n = size < b->size ? size : b->size;
    if ((r->dx & 0x02) && (!whole(v, lin, n) || copy(v, lin, b->phys, n, 0)))
        return fail(r, 0x07);
    buf_give(v, id);
    ok(r);
}

/* 8109h and 810Ah: the DDS's size of bytes between its region and its buffer from BX:CX on */
static void buf_copy(struct vds *v, struct vds_regs *r, int in)
{
    unsigned long size, lin, from = (unsigned long)r->bx << 16 | r->cx;
    unsigned char dds[16];
    struct vds_buf *b;

    if (mem_io(v, LIN(r->es, r->di), dds, 16, 0))
        return fail(r, 0x07);
    size = get32(dds), lin = LIN(get16(dds + 8), get32(dds + 4));
    if (!(b = buf_of(v, get16(dds + 10))))
        return fail(r, 0x0A);
    if (from > b->size || size > b->size - from)
        return fail(r, 0x0B);
    if (!whole(v, lin, size) || copy(v, lin, b->phys + from, size, in))
        return fail(r, 0x07);
    ok(r);
}

void vds_init(struct vds *v, const struct vds_ops *ops)
{
    memset(v, 0, sizeof *v);
    v->ops = *ops;
}

void vds_call(struct vds *v, struct vds_regs *r)
{
    unsigned ch = r->bx;

    r->zf = 0;
    switch (r->ax) {
    case 0x8102:
        r->ax = 0x0100;                         /* (1.0) */
        r->bx = VDS_PRODUCT, r->cx = 1;
        r->si = (unsigned short)(VDS_BUF_MAX >> 16), r->di = (unsigned short)(VDS_BUF_MAX & 0xFFFF);
        r->dx = 0;                              /* (not an XT's bus; no buffer in the first MB; no remapping; its
                                                   memory not physically contiguous: ask) */
        return ok(r);
    case 0x8103: return lock(v, r);
    case 0x8104: return unlock(v, r);
    case 0x8105: return sg_lock(v, r);
    case 0x8106: return sg_unlock(v, r);
    case 0x8107: return buf_request(v, r);
    case 0x8108: return buf_release(v, r);
    case 0x8109: return buf_copy(v, r, 1);
    case 0x810A: return buf_copy(v, r, 0);
    case 0x810B:
        if (ch > 7)
            return fail(r, 0x0C);
        if (v->off[ch] == 0xFF)
            return fail(r, 0x0D);
        v->off[ch]++;
        return ok(r);
    case 0x810C:
        if (ch > 7)
            return fail(r, 0x0C);
        if (!v->off[ch])
            return fail(r, 0x0E);
        r->zf = --v->off[ch] == 0;
        return ok(r);
    }
    fail(r, 0x0F);
}

int vds_buf_has(const struct vds *v, unsigned long phys)
{
    int i;

    for (i = 0; i < VDS_BUFS; i++)
        if (v->buf[i].used && phys >= v->buf[i].phys && phys - v->buf[i].phys < (unsigned long)v->buf[i].pages * PAGE)
            return 1;
    return 0;
}

unsigned vds_end(struct vds *v, void (*held)(void *ctx, unsigned long lin, unsigned long size), unsigned *bufs,
                 unsigned long *kept)
{
    unsigned n = 0;
    int i;

    *bufs = 0, *kept = 0;
    for (i = 0; i < VDS_LOCKS; i++)
        if (v->lock[i].used) {
            if (!v->lock[i].buf) {
                n++;
                if (held)
                    held(v->ops.ctx, v->lock[i].lin, v->lock[i].size);
            }
            v->lock[i].used = 0;
        }
    for (i = 0; i < VDS_BUFS; i++)
        if (v->buf[i].used) {
            ++*bufs;
            *kept += (unsigned long)v->buf[i].pages * PAGE;
            v->buf[i].used = 0;
        }
    return n;
}
