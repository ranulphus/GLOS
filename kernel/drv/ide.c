/* GLOS's own IDE driver (ide.h; docs/v1/native-dos.md, N1c): the channels found, kernel/drv/ata.c given their
 * ports and a clock.
 *
 * The channels: each PCI IDE function's two, at the legacy ports (1F0h/3F6h, 170h/376h) in compatibility mode or
 * at its BARs in native mode (progif bits 0 and 2); with no PCI IDE function, the ISA ports. At most four.
 *
 * The clock: GLOS's tick (1,024 Hz, near enough a millisecond for the time allowed). The disk cache drives the
 * driver from a trap's path, where interrupts are off: each look at the clock lets them in for a moment
 * (breathe), so a long transfer neither loses the tick nor stalls the network, and nothing else gets the
 * processor meanwhile. */
#include "ide.h"
#include "io.h"
#include "kprintf.h"
#include "pci.h"
#include "sched.h"
#include "timer.h"

#define IDE_CHANS 4

static struct ata_chan chans[IDE_CHANS];
static struct ata_dev devs[IDE_CHANS * 2];
static int nchans, probed;

static unsigned char k_in8(void *ctx, unsigned port)
{
    (void)ctx;
    return inb((u16)port);
}

static void k_out8(void *ctx, unsigned port, unsigned char v)
{
    (void)ctx;
    outb((u16)port, v);
}

static void k_in16s(void *ctx, unsigned port, unsigned short *buf, unsigned count)
{
    (void)ctx;
    __asm__ volatile("cld; rep insw" : "+D"(buf), "+c"(count) : "d"((u16)port) : "memory");
}

static void k_out16s(void *ctx, unsigned port, const unsigned short *buf, unsigned count)
{
    (void)ctx;
    __asm__ volatile("cld; rep outsw" : "+S"(buf), "+c"(count) : "d"((u16)port) : "memory");
}

static struct thread *patient;          /* the thread whose calls run with interrupts on (ide_patient): its waits
                                           take no moment of their own */

static void (*wait_hook)(void);

void ide_patient(int on) { patient = on ? current : 0; }

static void (*wait_nap)(void);

void ide_wait_hook(void (*fn)(void), void (*nap)(void)) { wait_hook = fn, wait_nap = nap; }

static unsigned long k_ms(void *ctx)
{
    (void)ctx;
    /* (A native machine's thread is patient too, N6a: its disk waits leave the processor to the others. The
       hooks are the system VM's alone.) */
    if (patient == current || current->user == TU_NDOS || current->patient_io) {
        int vm_own = patient == current;
        /* The system VM's DOS at work (kernel/vm/vdos.c): its call runs with interrupts on, as a program's wait
           for its disk does in the VM, so the clock ticks and other threads have their turns by the scheduler's
           own choice. (Until 2026-11-24 each look at the clock here gave the rest of the turn away, thread_yield:
           a wait looks hundreds of times, and beside one busy thread a DOS call took as many of that thread's
           turns.) The VM's own interrupts that wait are taken here too (the hook). */
        static struct waitq nap = WAITQ("disk");
        static u32 at, looks;
        u32 now;

        sti();
        if (wait_hook && vm_own)
            wait_hook();
        /* A wait that goes on is slept through a tick at a time after the first looks: the BIOS waits for a
           disk with the processor halted, and a wait that kept looking took this thread's full share of it
           from the others (an app's timer handler came late by the other threads' turns). */
        now = timer_ticks();
        if (now != at)
            at = now, looks = 0;
        else if (++looks >= (vm_own ? 64u : 1024u)) {
            /* (Another thread's (a machine's, DEFRAG's, an SFTP session's own DOS) looks longer first: its nap is a
               whole tick, where the VM's ends at the VM's next interrupt, and a drive busy for a moment after
               each sector it writes cost it most of a tick a sector: SFTP's 1 MB put in Loop A 2.9 s, 1.9 s with
               1024 looks, the VM's 1.8 s, 2026-12-02. It is preempted as any thread meanwhile: interrupts on.) */
            if (wait_nap && vm_own)
                wait_nap();
            else
                thread_wait(&nap, now + 1 ? now + 1 : 1);   /* (0 would be no end to it) */
            looks = 0;
            now = timer_ticks();
        }
        return now;
    }
    preempt_disable();                  /* (interrupts in for a moment, no other thread) */
    sti();
    __asm__ volatile("nop");
    cli();
    preempt_enable();
    return timer_ticks();
}

/* One thread's call at a time: a patient wait lets other threads run in the middle of a command (ide_patient), and
   one of them may want a disk too (a native machine's volume beside the system VM's DOS). The same thread again
   passes (a call made within a call's wait would be its own fault). */
static struct thread *holder;
static struct waitq holdq = WAITQ("disk");
static u32 held;

static void k_hold(void *ctx, int on)
{
    u32 f = irq_save();

    (void)ctx;
    if (on) {
        while (holder && holder != current)
            thread_block(&holdq);
        holder = current;
        held++;
    } else if (held && !--held) {
        holder = 0;
        thread_wake(&holdq);
    }
    irq_restore(f);
}

void ide_hold(int on) { k_hold(0, on); }

/* (2026-12-30, athlon64: glos reboot --force hung for good in power_flush's ata_flush, its hold never came: the
   cache's BIOS call (an INT 13h stuck retrying, a DMA command whose transfer never ran) held it) The hold within ms:
   0 held (ide_hold(0) lets it go; a call within it passes, the same thread), -1 another thread's still. Thread
   context. */
int ide_hold_for(unsigned ms)
{
    u32 f = irq_save();
    u32 end = timer_ticks() + ms * 1024u / 1000u;
    if (!end)
        end = 1;                                /* (0 would be no end to it) */
    while (holder && holder != current)
        if (!thread_wait(&holdq, end) && holder && holder != current) {
            irq_restore(f);
            return -1;
        }
    holder = current;
    held++;
    irq_restore(f);
    return 0;
}

/* A command that timed out (ata.c's transfer: a reset, then the sectors again a sector a block) said in the log, the
   first 16 times: until 2026-12-05 nothing told of them, and the P3's writes took ten seconds each, unseen, for
   days (its ALi M5229 and Maxtor 6L020J1). */
void ide_note(const struct ata_dev *d, unsigned resets0, int writing, unsigned long lba, unsigned long n)
{
    static unsigned said;

    if (d->resets != resets0 && said < 16) {
        said++;
        kprintf("GLOS-WARN ide-timeout %s lba=%lu n=%lu cmd=%02x status=%02x err=%02x resets=%u: reset, then a "
                "sector a block\n", writing ? "write" : "read", lba, n, d->last_cmd, d->status, d->err, d->resets);
    }
}

/* (2027-01-01, DOS-GL on athlon64: its SSD wedged busy on the first heavy write after a boot, and the BIOS, which
   never resets a drive, timed its INT 13h out and was called again for ever) ATA's soft reset on each channel whose
   drive reads busy (its alternate status BSY; a channel that reads FFh has none): for cache.c's [cache] recover.
   Each said before (the task file as the stuck command left it) and after. Thread context: up to 5 s a channel for
   its BSY to clear. The hold is not taken: the BIOS's stuck call has it, and the channel is what is stuck. The
   number reset. */
int ide_reset_busy(void)
{
    int i, n = 0;
    for (i = 0; i < nchans; i++) {
        u16 ctl = (u16)chans[i].ctl, base = (u16)chans[i].base;
        u8 alt, st;
        u32 t0, k;
        if (!ctl || !base)
            continue;
        alt = inb(ctl);
        if (alt == 0xFF || !(alt & 0x80))
            continue;
        kprintf("GLOS-IDE reset chan=%x/%x alt=%02x tf=%02x/%02x/%02x/%02x/%02x/%02x: busy under the BIOS's call\n",
                base, ctl, alt, inb((u16)(base + 1)), inb((u16)(base + 2)), inb((u16)(base + 3)),
                inb((u16)(base + 4)), inb((u16)(base + 5)), inb((u16)(base + 6)));
        outb(ctl, 0x06);                        /* SRST, nIEN */
        for (k = 0; k < 8; k++)
            inb(0x80);                          /* (5 us at least) */
        outb(ctl, 0x00);                        /* SRST off, the drive's interrupt on as the BIOS has it */
        thread_sleep_until(timer_ticks() + 3);  /* (2 ms before BSY means anything: ATA-4 9.2) */
        t0 = timer_ticks();
        while (((st = inb(ctl)) & 0x80) && timer_ticks() - t0 < 5u * 1024u)
            thread_sleep_until(timer_ticks() + 16);
        kprintf("GLOS-IDE reset chan=%x/%x alt=%02x after %u ms%s\n", base, ctl, st,
                (timer_ticks() - t0) * 1000u / 1024u, (st & 0x80) ? " (still busy)" : "");
        n++;
    }
    return n;
}

/* (2027-01-01, athlon64's SSD stalls, all within ~15 minutes of a power-up) A VIA VT6420-family SATA controller's
   (the VT8237A's 1106:0591, 3149, 5337, 5372, 7372: Linux's vt6420 type, drivers/ata/sata_via.c's facts) links kept
   out of partial and slumber: SControl's IPM set to 3 (both forbidden), as Linux writes 300h when it loads; DET left
   0 (a non-zero DET would reset the link) and SPD as it was. Its registers can hang the PC if touched mid-command
   (sata_via.c's note): only under the hold, taken within a second, so no BIOS call of the cache's or command of
   GLOS's is on the channel. Each port said, SStatus and SControl before and after. The ports changed, -1 the hold
   not had. */
int ide_sata_ipm_off(void)
{
    static const u16 ids[] = { 0x0591, 0x3149, 0x5337, 0x5372, 0x7372 };
    struct pci_dev *d;
    int i, k, port, n = 0;
    if (ide_hold_for(1000) != 0) {
        kprintf("GLOS-IDE sata-power: the disks busy a second: left as the BIOS has it\n");
        return -1;
    }
    for (i = 0; (d = pci_at(i)) != NULL; i++) {
        if (d->vendor != 0x1106)
            continue;
        for (k = 0; k < (int)(sizeof ids / sizeof ids[0]) && ids[k] != d->device; k++) ;
        if (k == (int)(sizeof ids / sizeof ids[0]) || !(d->bar[5] & 1) || !(d->bar[5] & ~3u))
            continue;
        for (port = 0; port < 2; port++) {
            u16 b = (u16)((d->bar[5] & ~3u) + (u32)port * 0x80u);
            u32 st = inl(b), ct = inl((u16)(b + 8)), nw;
            if ((st & 0xF) != 3)                /* (no device and its link there: nothing to keep awake) */
                continue;
            nw = (ct & ~0xF0Fu) | 0x300u;       /* IPM 3, DET 0, SPD as it was */
            if ((ct & 0xF0F) != 0x300)
                outl((u16)(b + 8), nw);
            kprintf("GLOS-IDE sata-power %02x:%02x.%u port=%d sstatus=%03x scontrol=%03x>%03x: partial and slumber "
                    "forbidden\n", d->bus, d->dev, d->fn, port, st & 0xFFF, ct & 0xFFF, inl((u16)(b + 8)) & 0xFFF);
            n++;
        }
    }
    ide_hold(0);
    return n;
}

/* (glos irq, 12-30) the hold's holder thread's name, or "-" */
const char *ide_holder(void) { return holder ? (holder->name ? holder->name : "?") : "-"; }

/* (a failure's log line: how deep the channels' hold is, 0 none, and whether this thread has it) */
unsigned ide_hold_depth(void) { return held | (holder == current ? 0x80000000u : 0); }

void ide_release(void)
{
    int i;

    for (i = 0; i < nchans; i++)
        if (chans[i].ctl)
            outb((u16)chans[i].ctl, 0x00);
}

static const struct ata_io kio = { k_in8, k_out8, k_in16s, k_out16s, k_ms, 0, k_hold };

static void add_chan(unsigned base, unsigned ctl)
{
    int i;

    for (i = 0; i < nchans; i++)
        if (chans[i].base == base)
            return;
    if (nchans == IDE_CHANS || !base || !ctl)
        return;
    chans[nchans].io = &kio;
    chans[nchans].base = base;
    chans[nchans].ctl = ctl;
    chans[nchans].selected = -1;
    nchans++;
}

static void find_chans(void)
{
    struct pci_dev *p;
    int i, pci = 0;

    for (i = 0; (p = pci_at(i)) != 0; i++) {
        if (p->class != 0x01 || p->subclass != 0x01)
            continue;
        pci = 1;
        if ((p->progif & 1) && (p->bar[0] & 1) && (p->bar[1] & 1))
            add_chan(p->bar[0] & ~3u, (p->bar[1] & ~3u) + 2);
        else
            add_chan(0x1F0, 0x3F6);
        if ((p->progif & 4) && (p->bar[2] & 1) && (p->bar[3] & 1))
            add_chan(p->bar[2] & ~3u, (p->bar[3] & ~3u) + 2);
        else
            add_chan(0x170, 0x376);
    }
    if (!pci) {
        add_chan(0x1F0, 0x3F6);
        add_chan(0x170, 0x376);
    }
}

int ide_probe(int own)
{
    int i, k, disks = 0;

    if (probed)
        goto count;
    probed = 1;
    find_chans();
    for (i = 0; i < nchans; i++) {
        int r = ata_probe(&chans[i], &devs[2 * i], own);

        for (k = 0; k < 2; k++) {
            struct ata_dev *d = &devs[2 * i + k];

            if (r || !d->present)
                continue;
            kprintf("GLOS-IDE dev=%d chan=%03x/%03x %s %s sectors=%u hi=%u mult=%u lba=%d lba48=%d model=\"%s\"\n",
                    2 * i + k, chans[i].base, chans[i].ctl, k ? "slave" : "master", d->atapi ? "atapi" : "ata",
                    (u32)d->sectors_lo, (u32)d->sectors_hi, d->multiple, d->lba, d->lba48, d->model);
        }
        if (r)
            kprintf("GLOS-IDE chan=%03x/%03x %s\n", chans[i].base, chans[i].ctl, r == ATA_ENODEV ? "none" : "timeout");
    }
count:
    for (i = 0; i < 2 * nchans; i++)
        disks += devs[i].present && !devs[i].atapi;
    return disks;
}

struct ata_dev *ide_dev(int i)
{
    return i >= 0 && i < 2 * nchans ? &devs[i] : 0;
}

unsigned ide_bios_error(const struct ata_dev *d, int r)
{
    if (r == ATA_ETIMEOUT)
        return 0x80;                    /* time out (not ready) */
    if (r == ATA_ERANGE)
        return 0x04;                    /* sector not found */
    if (r != ATA_EDEVICE)
        return 0x20;                    /* controller failure */
    if (d->status & 0x20)
        return 0xCC;                    /* write fault */
    if (d->err & 0x40)
        return 0x10;                    /* uncorrectable */
    if (d->err & 0x10)
        return 0x04;                    /* ID not found */
    if (d->err & 0x80)
        return 0x0A;                    /* bad sector flag */
    if (d->err & 0x01)
        return 0x02;                    /* address mark not found */
    return 0xBB;                        /* undefined */
}
