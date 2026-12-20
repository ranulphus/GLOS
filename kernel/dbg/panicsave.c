/*
 * Kernel panics kept for the next start (docs/v1/update-plan.md 5, UP3's first half; ROSS, 2026-12-17).
 *
 * <home>\CRASH\PANIC.DAT is made at a start: 64 KB, each of its 128 sectors marked "GLOS-PANIC-SLOT nnn id=X"
 * (X: 16 random hex digits, the file's own). Its sectors are found then (vdos_file_sectors: the file's chain on a
 * fixed drive GLOS's own IDE driver reads), the first read back through the driver to prove the map, and the
 * panic's report is ready to go: a header made now (the build, the CPU, the PCI cards by id and class, the
 * install's random id), the kernel's log's last 4 KB added at the panic.
 *
 * A panic (kernel/arch/cpu.c: panic(), double_fault()) then writes the report there in place, by the IDE driver's
 * polled commands with a clock of its own that never turns interrupts on, no hold, no file system call, no cluster
 * allocated. Each sector is read first and written only if it still carries its own mark: a file moved since the
 * start (DEFRAG) leaves the sectors someone else's, and those are never written. The first sector, the report's
 * first line, goes last, so a report cut short by the power is never taken for a whole one.
 *
 * The next start finds "GLOS-CRASH kind=panic" at the file's start and makes it a CRASHnnn.TXT beside it (the first
 * number free, as kernel/dbg/crash.c's are), its lines in DOS's CR LF and what is the PC's own taken out (its name,
 * MAC and IP addresses, paths outside GLOS's folder: the plan's "never"), then marks the file afresh. REPORT sends
 * CRASH\CRASH*.TXT with a hand report; kind=panic says GLOS stopped, not a program.
 *
 * A PC whose C: is the BIOS's (no GLOS driver for it), or on a removable disk, keeps no panic: said at the start.
 */
#include <string.h>

#include "glos/bootinfo.h"
#include "crash.h"
#include "io.h"
#include "kapi.h"
#include "kcfg.h"
#include "kfile.h"
#include "kprintf.h"
#include "lcon.h"
#include "mm.h"
#include "panicsave.h"
#include "pci.h"
#include "timer.h"
#include "vdos.h"
#include "vm.h"
#include "randombytes.h"
#include "../drv/ata.h"
#include "../fs/fsv.h"

#define SLOTS 128u
#define SIZE (SLOTS * 512u)
#define TAIL 4096u                              /* the log's last bytes in a report */

static struct ata_dev *pdev;                    /* the drive PANIC.DAT is on */
static u32 lba[SLOTS];
static char id[17];
static int armed;
static char *buf;                               /* SIZE bytes, kept from the start */
static char head[1536];                         /* the report's lines made at the start */
static u32 headn;
static u32 tsc_ms;                              /* TSC counts a millisecond (0: none, or not measured) */
static u64 tsc0;
static u32 slow_ms;

/* A sector's mark: its number and the file's id. */
static u32 mark(char *out, u32 i)
{
    return (u32)ksnprintf(out, 48, "GLOS-PANIC-SLOT %03u id=%s", i, id);
}

/* The polled commands' clock at a panic: the TSC where there is one, else about a millisecond of slow port reads a
   look (the 486's: port 80h, an ISA cycle each, about a microsecond). Interrupts stay off throughout. */
static unsigned long p_ms(void *ctx)
{
    (void)ctx;
    if (tsc_ms) {
        u64 d = rdtsc() - tsc0;
        u32 hi = (u32)(d >> 32), lo = (u32)d, q;
        if (hi >= tsc_ms)
            return 0xFFFFFFFFu;                 /* (days on: no division that overflows) */
        __asm__ volatile("divl %2" : "=a"(q) : "d"(hi), "r"(tsc_ms), "a"(lo));
        return q;
    }
    for (u32 k = 0; k < 1000; k++)
        inb(0x80);
    return ++slow_ms;
}

static void add(const char *fmt, ...)
{
    __builtin_va_list ap;
    if (headn + 2 >= sizeof head)
        return;
    __builtin_va_start(ap, fmt);
    headn += (u32)kvsnprintf(head + headn, sizeof head - headn - 2, fmt, ap);
    __builtin_va_end(ap);
    if (headn > sizeof head - 2)
        headn = sizeof head - 2;
    head[headn++] = '\n';
}

static void cpuid(u32 leaf, u32 r[4])
{
    __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(leaf), "c"(0));
}

/* The header: the build, the CPU, the cards, the install's id (never the PC's name or anything of its users'). */
static void make_head(const char *home)
{
    char path[96], inst[40];
    struct pci_dev *d;
    int i, n;

    headn = 0;
    add("GLOS-CRASH kind=panic build=%s api=%u.%u", api2_build(), GLOS_MAJOR, GLOS_MINOR);
    if (vm.bi->cpuid_edx) {
        u32 r[4], v[4];
        char vendor[13];
        cpuid(0, r);
        memcpy(vendor, &r[1], 4);
        memcpy(vendor + 4, &r[3], 4);
        memcpy(vendor + 8, &r[2], 4);
        vendor[12] = 0;
        cpuid(1, v);
        add("cpu vendor=%s family=%u model=%u stepping=%u", vendor, ((v[0] >> 8) & 15) + ((v[0] >> 20) & 0xFF),
            ((v[0] >> 4) & 15) | (((v[0] >> 8) & 15) >= 6 ? ((v[0] >> 16) & 15) << 4 : 0), v[0] & 15);
    } else {
        add("cpu no-cpuid");
    }
    for (i = 0; (d = pci_at(i)) != 0; i++)
        add("card %02x:%02x.%u %04x:%04x class=%02x%02x%02x", d->bus, d->dev, d->fn, d->vendor, d->device,
            d->class, d->subclass, d->progif);
    ksnprintf(path, sizeof path, "%s\\INSTALL.ID", home);
    n = kfile_read(path, inst, 32);
    if (n == 32) {
        inst[32] = 0;
        add("install=%s", inst);
    }
    add("log:");
}

/* The TSC's rate, against the timer's 1024 ticks a second over an eighth of one. */
static void measure(void)
{
    u32 t, k;
    u64 a, b;
    if (!(vm.bi->cpuid_edx & 0x10))
        return;
    t = timer_ticks();
    while (timer_ticks() == t)
        thread_sleep_until(t + 1);
    t = timer_ticks();
    a = rdtsc();
    thread_sleep_until(t + 128);
    k = timer_ticks() - t;
    b = rdtsc();
    if (k)                                      /* (32 bits: an eighth of a second's counts; 1024/1000 = 128/125) */
        tsc_ms = (u32)(b - a) / k / 125u * 128u;
}

/* "X:\..." that isn't under GLOS's folder, a MAC, an IPv4 address and the PC's name: taken out of a line. */
static int is_hex(char c) { return (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'f'); }
static int is_dig(char c) { return c >= '0' && c <= '9'; }
static int is_word(char c) { return is_dig(c) || ((c | 32) >= 'a' && (c | 32) <= 'z') || c == '_'; }

static u32 redact(const char *in, u32 n, char *out, u32 room, const char *home, const char *name)
{
    u32 i = 0, o = 0, hl = (u32)strlen(home), nl = (u32)strlen(name), k;
    while (i < n && o + 24 < room) {
        const char *p = in + i;
        if (n - i >= 17 && is_hex(p[0]) && is_hex(p[1]) && p[2] == ':' && is_hex(p[3]) && is_hex(p[4]) && p[5] == ':'
            && is_hex(p[15]) && is_hex(p[16]) && p[14] == ':') {
            memcpy(out + o, "xx:xx:xx:xx:xx:xx", 17);
            o += 17, i += 17;
            continue;
        }
        if (is_dig(p[0]) && (i == 0 || !is_dig(p[-1]))) {      /* a.b.c.d, but private ones kept (10/8,
                                                   172.16/12, 192.168/16, 127/8: they name no one and explain a network's
                                                   faults; REPORT's scrub keeps them too) */
            u32 j = i, dots = 0, q[4] = { 0, 0, 0, 0 };
            while (j < n && (is_dig(in[j]) || in[j] == '.')) {
                if (in[j] == '.')
                    dots++;
                else if (dots < 4)
                    q[dots] = q[dots] * 10 + (u32)(in[j] - '0');
                j++;
            }
            if (dots == 3 && in[j - 1] != '.' && !(q[0] == 10 || q[0] == 127 || (q[0] == 192 && q[1] == 168)
                                                   || (q[0] == 172 && q[1] >= 16 && q[1] <= 31))) {
                memcpy(out + o, "a.b.c.d", 7);
                o += 7, i = j;
                continue;
            }
        }
        if (n - i >= 3 && ((p[0] | 32) >= 'a' && (p[0] | 32) <= 'z') && p[1] == ':' && p[2] == '\\'
            && (i == 0 || p[-1] == ' ' || p[-1] == '=' || p[-1] == '"')) {
            for (k = 0; k < hl && i + k < n && (in[i + k] | 32) == (home[k] | 32); k++) ;
            if (k < hl) {                       /* (not GLOS's own folder: what follows, to a space or quote, out) */
                memcpy(out + o, "<path>", 6);
                o += 6;
                while (i < n && in[i] != ' ' && in[i] != '"' && in[i] != '\n')
                    i++;
                continue;
            }
        }
        if (nl >= 2 && n - i >= nl && (i == 0 || !is_word(p[-1]))) {      /* (the name as a whole word, its own
                                                   case: never GLOS's own GLOS-... words) */
            for (k = 0; k < nl && in[i + k] == name[k]; k++) ;
            if (k == nl && (i + nl == n || (!is_word(in[i + nl]) && in[i + nl] != '-'))) {
                memcpy(out + o, "<pc>", 4);
                o += 4, i += nl;
                continue;
            }
        }
        if (p[0] == '\n')
            out[o++] = '\r';
        out[o++] = p[0];
        i++;
    }
    return o;
}

/* A kept report made CRASHnnn.TXT beside PANIC.DAT: 0, or -1 (none written; the report stays where it is). */
static int keep(const char *home, const char *dir, const char *text, u32 n)
{
    char path[96], one[1], name[64] = "";
    char *out;
    u32 len;
    int i, r;

    kcfg_get("net", "hostname", name, sizeof name);
    if (!strcmp(name, "glos"))
        name[0] = 0;                            /* (the default name is no one's) */
    for (i = 0; i < 1000; i++) {
        ksnprintf(path, sizeof path, "%s\\CRASH%03d.TXT", dir, i);
        if (kfile_read(path, one, 1) == KFILE_NONE)
            break;
    }
    if (i == 1000 || !(out = kmalloc(n * 2 + 64)))
        return -1;
    len = redact(text, n, out, n * 2 + 64, home, name);
    r = kfile_write(path, out, len);
    kfree(out);
    if (r != 0)
        return -1;
    kprintf("GLOS-CRASH file=%s kind=panic\n", path);
    if (crash_notice)                           /* (the desktop, if it is up: it only queues the path, crash.h) */
        crash_notice(path, "");
    {
        char note[128];
        ksnprintf(note, sizeof note, "GLOS stopped last time (a panic). Its report: %s", path);
        lcon_note(note);
    }
    return 0;
}

/* PANIC.DAT marked afresh, a new id: 0 or -1. */
static int fresh(const char *path)
{
    u8 r[8];
    const char *rest;
    struct fsv_vol *v;
    u32 i, n;

    randombytes(r, sizeof r);
    for (i = 0; i < 8; i++)
        ksnprintf(id + i * 2, 3, "%02x", r[i]);
    memset(buf, ' ', SIZE);
    for (i = 0; i < SLOTS; i++) {
        n = mark(buf + i * 512, i);
        buf[i * 512 + n] = ' ';
        buf[i * 512 + 510] = '\r';
        buf[i * 512 + 511] = '\n';
    }
    if (kfile_write(path, buf, SIZE) != 0)
        return -1;
    if ((v = kfile_volume(path, &rest)) != 0)
        fsv_flush(v);
    return 0;
}

void panic_save_arm(const char *home)
{
    char dir[80], path[96];
    u8 *sec;
    u32 size = 0, i;
    int n;
    unsigned long done;

    ksnprintf(dir, sizeof dir, "%s\\CRASH", home);
    ksnprintf(path, sizeof path, "%s\\PANIC.DAT", dir);
    if (!vdos_path_ide(home)) {                 /* (GLOS's folder on the BIOS's disk, a stick or a floppy: nothing
                                                   made there, GLOS, 2026-12-17) */
        kprintf("GLOS-PSAVE off why=not-glos-disk\n");
        return;
    }
    kfile_mkdir(dir);                           /* (there already: -1, as good) */
    if (!buf && !(buf = kmalloc(SIZE))) {
        kprintf("GLOS-PSAVE off why=memory\n");
        return;
    }
    n = kfile_read_at(path, 0, buf, SIZE, &size);
    if (n > 21 && !strncmp(buf, "GLOS-CRASH kind=panic", 21)) {
        u32 len = 0;
        while (len < (u32)n && buf[len])
            len++;
        if (keep(home, dir, buf, len) != 0) {   /* (kept nowhere else: PANIC.DAT stays as it is, and no panic of
                                                   this start's goes over it) */
            kprintf("GLOS-PSAVE off why=report-not-kept\n");
            return;
        }
        n = 0;                                  /* (marked afresh) */
    }
    if (n != (int)SIZE || strncmp(buf, "GLOS-PANIC-SLOT 000 id=", 23) != 0) {
        if (fresh(path) != 0) {
            kprintf("GLOS-PSAVE off why=file\n");
            return;
        }
    } else {
        memcpy(id, buf + 23, 16);
        id[16] = 0;
    }
    n = vdos_file_sectors(path, &pdev, lba, SLOTS);
    if (n != (int)SLOTS) {
        kprintf("GLOS-PSAVE off why=%s sectors=%d\n", n < 0 ? "not-glos-disk" : "short", n);
        return;
    }
    sec = (u8 *)buf;                            /* (the buffer's first sector, read back from the disk itself) */
    memset(sec, 0, 512);
    i = mark(head, 0);
    if (ata_read(pdev, lba[0], 0, 1, sec, &done) != 0 || memcmp(sec, head, i) != 0) {
        kprintf("GLOS-PSAVE off why=map lba=%u\n", lba[0]);
        return;
    }
    make_head(home);
    measure();
    armed = 1;
    kprintf("GLOS-PSAVE armed lba=%u sectors=%u tsc_ms=%u head=%u\n", lba[0], SLOTS, tsc_ms, headn);
}

void panic_save(void)
{
    static int once;
    static u8 sec[512];
    static char want[48];
    struct ata_io io;
    struct ata_chan ch;
    struct ata_dev d;
    unsigned long done;
    u32 len, nsec, i, k, ok = 0;

    if (!armed || once)
        return;
    once = 1;
    memcpy(buf, head, headn);
    len = headn + klog_read(buf + headn, TAIL);
    if (len > SIZE - 1)
        len = SIZE - 1;
    buf[len++] = 0;
    nsec = (len + 511) / 512;
    memset(buf + len, 0, nsec * 512 - len);
    io = *pdev->ch->io;                         /* (the driver's own commands, by a channel of the panic's own: its
                                                   clock never turns interrupts on, and no other thread is waited for) */
    io.ms = p_ms;
    io.hold = 0;
    ch = *pdev->ch;
    ch.io = &io;
    ch.selected = -1;
    d = *pdev;
    d.ch = &ch;
    tsc0 = tsc_ms ? rdtsc() : 0;
    if (io.in8(io.ctx, ch.ctl) & 0x80) {        /* (BSY: a command of the driver's cut short by the panic, or a
                                                   transfer of a machine's: the channel soft-reset, as ata_probe's,
                                                   then waited for, two seconds at most; GLOS, 2026-12-17) */
        u32 t;
        io.out8(io.ctx, ch.ctl, 0x06);          /* (SRST, nIEN) */
        for (t = p_ms(0); p_ms(0) - t < 2;) ;
        io.out8(io.ctx, ch.ctl, 0x02);
        for (t = p_ms(0); p_ms(0) - t < 2000 && (io.in8(io.ctx, ch.ctl) & 0x80);) ;
        kprintf("GLOS-PSAVE reset status=%02x\n", io.in8(io.ctx, ch.ctl));
        d.multiple = 0;                         /* (SRST put back the drive's power-on setting: no READ/WRITE MULTIPLE
                                                   block, as ata.c's recover() knows; single sectors, all a slot needs) */
    }
    for (k = 0; k < nsec; k++) {
        i = (k + 1) % nsec;                     /* (1, 2 ... the first sector last) */
        if (ata_read(&d, lba[i], 0, 1, sec, &done) != 0)
            break;
        if (memcmp(sec, want, mark(want, i)) != 0)
            break;                              /* (not PANIC.DAT's sector now: never written) */
        if (ata_write(&d, lba[i], 0, 1, buf + i * 512, &done) != 0)
            break;
        ok++;
    }
    ata_flush(&d);
    kprintf("GLOS-PSAVE written=%u of %u\n", ok, nsec);
}
