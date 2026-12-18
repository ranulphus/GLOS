/* PCI configuration mechanism 1 (supervisor.md §10). Each access writes the
 * address to CF8h and uses CFCh with interrupts off, so the system VM's
 * own accesses (vm/vdev.c, which rewrites CF8h before every data access)
 * never interleave with the kernel's. */
#include "io.h"
#include "kprintf.h"
#include "pci.h"

static struct pci_dev devs[PCI_MAX];
static int ndevs;

static u32 irq_off(void)
{
    u32 f;
    __asm__ volatile("pushfl; popl %0; cli" : "=r"(f) :: "memory");
    return f;
}

static void irq_on(u32 f)
{
    if (f & 0x200)
        sti();
}

static u32 addr(u32 bus, u32 dev, u32 fn, u32 reg)
{
    return 0x80000000u | (bus << 16) | (dev << 11) | (fn << 8) | (reg & 0xFC);
}

u32 pci_read32(u32 bus, u32 dev, u32 fn, u32 reg)
{
    u32 f = irq_off(), v;
    outl(0xCF8, addr(bus, dev, fn, reg));
    v = inl(0xCFC);
    irq_on(f);
    return v;
}

void pci_write32(u32 bus, u32 dev, u32 fn, u32 reg, u32 v)
{
    u32 f = irq_off();
    outl(0xCF8, addr(bus, dev, fn, reg));
    outl(0xCFC, v);
    irq_on(f);
}

/* One byte of a register (F3xE4's select bits: kernel/drv/hwmon.c, whose other bytes hold a bit a write of 1 to
   which would trip the CPU off). */
void pci_write8(u32 bus, u32 dev, u32 fn, u32 reg, u8 v)
{
    u32 f = irq_off();
    outl(0xCF8, addr(bus, dev, fn, reg));
    outb((u16)(0xCFC + (reg & 3)), v);
    irq_on(f);
}

/* A BAR's size, by the all-ones write, with interrupts off (nothing of GLOS's or DOS's runs meanwhile; a BIOS's
   SMI could, for a moment, as under any system that sizes them). The upper half of a 64-bit BAR: 0. */
static u32 size_of(u32 bus, u32 dev, u32 fn, u32 reg, u32 v)
{
    u32 f, got, mask;
    if (!v)
        return 0;
    f = irq_off();
    outl(0xCF8, addr(bus, dev, fn, reg));
    outl(0xCFC, 0xFFFFFFFFu);
    got = inl(0xCFC);
    outl(0xCFC, v);
    irq_on(f);
    mask = (v & 1) ? (got & ~3u) | 0xFFFF0000u : got & ~15u;    /* (an I/O BAR's upper 16 bits may read 0) */
    return mask ? ~mask + 1 : 0;
}

static void add(u32 bus, u32 dev, u32 fn)
{
    struct pci_dev *d = &devs[ndevs++];
    u32 id = pci_read32(bus, dev, fn, 0), cls = pci_read32(bus, dev, fn, 8), i, nbar, sub;
    d->bus = (u8)bus;
    d->dev = (u8)dev;
    d->fn = (u8)fn;
    d->vendor = (u16)id;
    d->device = (u16)(id >> 16);
    d->class = (u8)(cls >> 24);
    d->subclass = (u8)(cls >> 16);
    d->progif = (u8)(cls >> 8);
    d->rev = (u8)cls;
    d->hdr = (u8)((pci_read32(bus, dev, fn, 0x0C) >> 16) & 0x7F);
    i = pci_read32(bus, dev, fn, 0x3C);
    d->irq = (u8)i;
    d->pin = (u8)(i >> 8);
    d->keeper = DEV_DOS;
    nbar = d->hdr == 0 ? 6 : d->hdr == 1 ? 2 : d->hdr == 2 ? 1 : 0;    /* (a bridge's registers after them are others) */
    sub = d->hdr == 0 ? pci_read32(bus, dev, fn, 0x2C) : d->hdr == 2 ? pci_read32(bus, dev, fn, 0x40) : 0;
    d->sub_vendor = (u16)sub, d->sub_device = (u16)(sub >> 16);
    for (i = 0; i < 6; i++) {
        d->bar[i] = i < nbar ? pci_read32(bus, dev, fn, 0x10 + i * 4) : 0;
        d->bar_size[i] = 0;
    }
    for (i = 0; i < nbar; i++) {
        d->bar_size[i] = size_of(bus, dev, fn, 0x10 + i * 4, d->bar[i]);
        if (!(d->bar[i] & 1) && (d->bar[i] & 6) == 4)
            i++;                                /* (a 64-bit BAR: the next is its upper half) */
    }
}

char *pci_where(const struct pci_dev *d, char *b)
{
    ksnprintf(b, 8, "%02x:%02x.%u", d->bus, d->dev, d->fn);
    return b;
}

/* Every function on buses 0-7 (enough for the machines GLOS targets). */
int pci_scan(void)
{
    u32 bus, dev, fn, hdr;
    ndevs = 0;
    for (bus = 0; bus < 8; bus++)
        for (dev = 0; dev < 32; dev++) {
            if ((pci_read32(bus, dev, 0, 0) & 0xFFFF) == 0xFFFF)
                continue;
            hdr = pci_read32(bus, dev, 0, 0x0C) >> 16;
            for (fn = 0; fn < ((hdr & 0x80) ? 8u : 1u) && ndevs < PCI_MAX; fn++)
                if ((pci_read32(bus, dev, fn, 0) & 0xFFFF) != 0xFFFF)
                    add(bus, dev, fn);
        }
    kprintf("GLOS-PCI devices=%u\n", ndevs);
    return ndevs;
}

struct pci_dev *pci_find(u16 vendor, u16 device, int nth)
{
    int i;
    for (i = 0; i < ndevs; i++)
        if (devs[i].vendor == vendor && devs[i].device == device && nth-- == 0)
            return &devs[i];
    return NULL;
}

struct pci_dev *pci_at(int i) { return i >= 0 && i < ndevs ? &devs[i] : NULL; }

void pci_claim(struct pci_dev *d)
{
    d->keeper = DEV_GLOS;
    d->taking = 0;                              /* (taken: dev_take_line's mark done with) */
    kprintf("GLOS-PCI claim=%02x:%02x.%u id=%04x:%04x irq=%u\n", d->bus, d->dev, d->fn, d->vendor, d->device,
            d->irq);
}

struct pci_dev *pci_by_addr(u32 cf8)
{
    int i;
    u32 bus = (cf8 >> 16) & 0xFF, dev = (cf8 >> 11) & 0x1F, fn = (cf8 >> 8) & 7;
    for (i = 0; i < ndevs; i++)
        if (devs[i].bus == bus && devs[i].dev == dev && devs[i].fn == fn)
            return &devs[i];
    return NULL;
}

int pci_owned_addr(u32 cf8)
{
    struct pci_dev *d = pci_by_addr(cf8);
    int i;

    if (d)
        return d->keeper == DEV_GLOS;
    /* Another function of a device GLOS keeps whose scan found only its function 0: one that ignores the function
       number answers there as itself (86Box's NE2000 PCI at 00:08.1-7, 2026-12-02: GLOS's card again, seen by a
       program that walks every function). */
    if (!(d = pci_by_addr(cf8 & ~0x700u)) || d->keeper != DEV_GLOS)
        return 0;
    for (i = 0; i < ndevs; i++)
        if (devs[i].bus == d->bus && devs[i].dev == d->dev && devs[i].fn)
            return 0;                           /* (a multi-function device: its other functions are their own) */
    return 1;
}

/* Where PCI memory BARs and enabled expansion-ROM BARs start below 1 MB, for
   the stub's page of upper memory (docs/upper-memory.md, Which page). Read
   only: a BAR isn't sized (that takes a write), so it claims the page it
   starts in. A 64-bit BAR's upper half must be 0. */
u32 pci_low_claims(u32 *out, u32 max)
{
    u32 n = 0, k, v, type, nbar;
    int i;
    for (i = 0; i < ndevs; i++) {
        struct pci_dev *d = &devs[i];
        type = (pci_read32(d->bus, d->dev, d->fn, 0x0C) >> 16) & 0x7F;
        nbar = type == 0 ? 6 : type == 1 ? 2 : 0;
        for (k = 0; k < nbar; k++) {
            v = pci_read32(d->bus, d->dev, d->fn, 0x10 + k * 4);
            if (v & 1)                          /* I/O */
                continue;
            if ((v & 6) == 4 && pci_read32(d->bus, d->dev, d->fn, 0x10 + ++k * 4))
                continue;                       /* 64-bit, above 4 GB */
            if ((v & ~0xFu) && (v & ~0xFu) < 0x100000u && n < max)
                out[n++] = v & ~0xFu;
        }
        if (nbar) {
            v = pci_read32(d->bus, d->dev, d->fn, type == 0 ? 0x30 : 0x38);
            if ((v & 1) && (v & ~0x7FFu) < 0x100000u && n < max)
                out[n++] = v & ~0x7FFu;
        }
    }
    return n;
}

int pci_uses_line(const struct pci_dev *d) { return d->pin >= 1 && d->pin <= 4 && d->irq >= 1 && d->irq < 16; }

/* The video card's linear framebuffer, by PCI: the display device's first prefetchable memory BAR (the
   framebuffer; registers are never prefetchable), sized as PCI sizes one. Its base in *base, the card in *card
   (if asked), and its size, capped: 32 MB (most cards of the period have no more behind it), 16 MB for S3's,
   whose 64 MB range has the card's registers at its sixteenth megabyte, and more for the later cards below. 0:
   none found. (kernel/arch/mtrr.c's write-combining: the MTRR command and [display] write_combining.) */
/* A memory BAR's size, by the all-ones write (interrupts off for it: nothing decodes there meanwhile). */
static u32 bar_size(const struct pci_dev *d, int k)
{
    u32 reg = 0x10 + 4u * (u32)k, size, f = irq_save();
    pci_write32(d->bus, d->dev, d->fn, reg, 0xFFFFFFFFu);
    size = ~(pci_read32(d->bus, d->dev, d->fn, reg) & ~15u) + 1;
    pci_write32(d->bus, d->dev, d->fn, reg, d->bar[k]);
    irq_restore(f);
    return size;
}

/* BAR k's kind for the two below: 1 a memory BAR at a 32-bit address (a 32-bit BAR, or a 64-bit one whose high half,
   BAR k + 1, is 0: the GeForce 6200's framebuffer, BAR 1, p4cuda), 0 anything else (I/O, below 1 MB's kind, a 64-bit
   BAR above 4 GB). A 64-bit BAR's high half is never a BAR of its own: *next is where the next one is. */
static int bar_mem32(const struct pci_dev *d, int k, int *next)
{
    u32 b = d->bar[k];
    *next = k + 1;
    if (b & 1)
        return 0;
    if ((b & 6) == 4) {
        *next = k + 2;
        return k < 5 && !d->bar[k + 1];
    }
    return !(b & 6);
}

/* 1 if the bytes from base are all inside one memory range of a video card's own (a memory BAR of a
   display-class function at a 32-bit address, above 1 MB): what may be made write-combining a page at a time
   (kernel/arch/mtrr.c's mtrr_wc_page), and nothing else may. */
int pci_video_mem(u32 base, u32 bytes)
{
    struct pci_dev *d;
    int i, k, next;
    if (!bytes || base + bytes < base)
        return 0;
    for (i = 0; (d = pci_at(i)) != 0; i++) {
        if (d->class != 0x03)
            continue;
        for (k = 0; k < 6; k = next) {
            u32 b = d->bar[k], size;
            int mem = bar_mem32(d, k, &next);
            if (!b || !mem || (b & ~15u) < 0x100000u || base < (b & ~15u))
                continue;
            size = bar_size(d, k);
            if (size >= 0x1000u && !(size & (size - 1)) && base - (b & ~15u) < size && bytes <= size - (base - (b & ~15u)))
                return 1;
        }
    }
    return 0;
}

/* /SHAREIRQ, a test's (docs/devices.md, step D2): Loop A's 86Box boards give every PCI card a line of its own,
   and two of GLOS's drivers on one line could not be tried there. The first sound card's interrupt is led to the
   first network card's line by the chipset's own routing: on a PIIX (8086:7000, 7110: configuration 60h-63h, a
   PIRQ's IRQ each) the PIRQ that led to the sound card's IRQ is led to the network card's, and every function
   that was on the old IRQ is told (its line register, and GLOS's list). */
void pci_share_test(void)
{
    struct pci_dev *isa = pci_find(0x8086, 0x7110, 0), *net = 0, *snd = 0, *d;
    u32 route, k, old, now, moved = 0;
    int i;
    if (!isa)
        isa = pci_find(0x8086, 0x7000, 0);
    for (i = 0; (d = pci_at(i)) != 0; i++) {
        if (!net && d->class == 0x02 && pci_uses_line(d))
            net = d;
        if (!snd && d->class == 0x04 && pci_uses_line(d))
            snd = d;
    }
    if (!isa || !net || !snd || net->irq == snd->irq) {
        kprintf("GLOS-PCI shareirq none router=%u net=%u sound=%u\n", isa != 0, net ? net->irq : 0, snd ? snd->irq : 0);
        return;
    }
    old = snd->irq, now = net->irq;
    route = pci_read32(isa->bus, isa->dev, isa->fn, 0x60);
    for (k = 0; k < 4; k++)
        if (((route >> (8 * k)) & 0x8F) == old) {
            route = (route & ~(0xFFu << (8 * k))) | (now << (8 * k));
            moved++;
        }
    if (!moved) {
        kprintf("GLOS-PCI shareirq none route=%08x sound=%u\n", route, old);
        return;
    }
    pci_write32(isa->bus, isa->dev, isa->fn, 0x60, route);
    for (i = 0; (d = pci_at(i)) != 0; i++)
        if (d->pin && d->irq == old) {
            d->irq = (u8)now;
            pci_write32(d->bus, d->dev, d->fn, 0x3C, (pci_read32(d->bus, d->dev, d->fn, 0x3C) & ~0xFFu) | now);
        }
    kprintf("GLOS-PCI shareirq irq=%u was=%u route=%08x\n", now, old, route);
}

u32 pci_lfb_range(u32 *base, const struct pci_dev **card)
{
    struct pci_dev *d;
    int i, k, next;
    for (i = 0; (d = pci_at(i)) != 0; i++) {
        if (d->class != 0x03)
            continue;
        for (k = 0; k < 6; k = next) {
            /* (The range's most: 16 MB for S3's, 32 MB for the rest; 64 MB for the Radeon 7000 (1002:5159) and the
               Radeon 7500 LE (1002:5157), whose frame buffers and BARs are 64 MB and whose registers are in a BAR
               of their own: DOS-GL, bench B, 2026-11-24. 64 MB too for the X550 (1002:5B63), whose 128 MB BAR is
               two 64 MB apertures of the same memory, the second byte-swapped: the first alone, as the native-dos
               session measured, 2026-11-25. 128 MB for the GeForce FX 5200 (NV34, 10DE:0322), its BAR 1 whole:
               DOS-GL's trial on bench G, 2026-12-01; and for the GeForce 6200 (NV43, 10DE:014F), whose BAR 1 is a
               64-bit one: p4cuda, 2026-12-02. 256 MB for the GeForce 7600 GT (G73, 10DE:0391), its BAR 1 (64-bit)
               whole: p4cuda, the same evening.) */
            u32 b = d->bar[k], size, cap = d->vendor == 0x5333 ? 16u << 20
                                           : d->vendor == 0x1002 && (d->device == 0x5159 || d->device == 0x5157
                                                                     || d->device == 0x5B63)
                                             ? 64u << 20
                                           : d->vendor == 0x10DE && (d->device == 0x0322 || d->device == 0x014F)
                                             ? 128u << 20
                                           : d->vendor == 0x10DE && d->device == 0x0391 ? 256u << 20 : 32u << 20;
            /* (BAR 0 is the framebuffer whatever its flags say on Matrox's G-series (86Box's G100 has it not
               prefetchable) and on S3's ViRGE family, whose one 64 MB BAR has its registers at +16 MB and so isn't
               marked prefetchable: the Trio3D (5333:8904) on bench A wasn't found at all, DOS-GL 2026-12-03. The
               16 MB cap above keeps a range off those registers.) */
            /* (The Savage4, 5333:8A22, bench E: BAR 0 its 512 KB of registers, BAR 1 the frame buffer's 128 MB
               aperture, of which its memory (32 MB there) is linear and the tiled windows follow: BAR 1, whatever
               its flags, its first 32 MB. DOS-GL, 2026-12-06) */
            /* (The Permedia 2, 104C:3D07 (TI's: bench E's CT6610) and 3D3D:0007, and the Permedia 2v, 3D3D:0009: none
               of its BARs is marked prefetchable. BAR 0 its 128 KB of registers, BARs 1 and 2 two 8 MB apertures
               onto the same memory (4 MB on bench E); BAR 2 is the frame buffer, X.Org's region 2, whole: a
               machine's DOS-GL maps BAR 0 and it, and without a range here every map was refused (0800h's 8021h:
               GLQuake from a batch file, DOS-GL, 2026-12-11).) */
            int pm2 = (d->vendor == 0x104C && d->device == 0x3D07)
                      || (d->vendor == 0x3D3D && (d->device == 0x0007 || d->device == 0x0009));
            int savage4 = d->vendor == 0x5333 && d->device == 0x8A22;
            int fb0 = (d->vendor == 0x102B || (d->vendor == 0x5333 && !savage4)) && k == 0;
            int fb1 = savage4 && k == 1;
            int fb2 = pm2 && k == 2;
            int mem = bar_mem32(d, k, &next);
            if (pm2 && k != 2)
                continue;
            if (!b || !mem || (!(b & 8) && !fb0 && !fb1 && !fb2))     /* (I/O, below 1 MB's or above 4 GB; not
                                                                           prefetchable) */
                continue;
            size = bar_size(d, k);
            if (size < (1u << 20) || (size & (size - 1)))
                continue;
            *base = b & ~15u;
            if (card)
                *card = d;
            if (savage4)
                cap = 32u << 20;
            return size < cap ? size : cap;
        }
    }
    return 0;
}
