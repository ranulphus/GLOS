/* Loadable drivers, the kernel's side (docs/v1/loadable-drivers-plan.md K2; kmod.h): the pack read once from the
 * kernel's own file at the start, a kind's drivers linked and started in their order when that kind's turn comes
 * (the network cards' from nic.c's probe), the ones that claim a card kept and the others let go, and the pack's
 * memory freed once nothing more may want it.
 *
 * The file: GLOS's folder (GLOS.CFG's) and GLOSK.BIN, or with BI_F_OTHERKERNEL (this start's kernel was another:
 * GLOSK.PRV, BOOTNEXT's) GLOSK.PRV first; whichever has a trailer whose stamp is this image's own sum (its header's
 * KERNEL_SUM word, entry.S): a kernel never takes another build's drivers (the benches' scripts copy a new GLOSK.BIN
 * over the running kernel's: ROSS, 2026-12-16). Read once, at the start: later the file may be another's. */
#include <string.h>

#include "glos/bootinfo.h"
#include "kfile.h"
#include "kmod.h"
#include "../../loader/inflate.h"
#include "kprintf.h"
#include "mm.h"
#include "nic.h"
#include "sched.h"
#include "timer.h"
#include "vm.h"
#include "own.h"
#include "display.h"
#include "mgamod.h"
#include "io.h"

#define MAX_LINKED 24

extern const u32 _start[];                      /* (entry.S: the image's header; [4] "ASUM", [5] its sum) */

static u8 *pack;                                /* the pack as read, or 0 */
static u32 pack_len;
static char pack_from[80];
static const char *pack_why = "not-read";

static struct {
    struct kmod_image im;
    u32 claims;                                 /* 1: its start claimed a card */
} linked[MAX_LINKED];
static u32 nlinked;

static char refused[4][64];                     /* the last refusals, for glos kmod */
static u32 nrefused;

static u32 resolve(void *ctx, const char *name)
{
    u32 i;
    (void)ctx;
    for (i = 0; i < kmod_nexports; i++)
        if (!strcmp(kmod_exports[i].name, name))
            return kmod_exports[i].addr;
    return 0;
}

static void *alloc(void *ctx, u32 n)
{
    void *p = kmalloc(n);
    (void)ctx;
    if (p)
        memset(p, 0, n);
    return p;
}

static void refuse(const char *name, const char *why, const char *what)
{
    kprintf("GLOS-KMOD refuse name=%s why=%s%s%s\n", name, why, *what ? " what=" : "", what);
    ksnprintf(refused[nrefused++ % 4], sizeof refused[0], "%s %s %s", name, why, what);
}

/* One candidate file: its trailer, then its pack, checked. 0, or -1 with pack_why. */
/* A file's length to the end of a pack that follows its image (its header's file_size, then the pack at the next
   4-byte boundary, then its trailer), or 0 where none does. A kernel received by the loader is in GLOSK.RCV's 3 MB,
   the rest of it what was there before: its pack is found so, not at the file's end (starts.c's keep cuts it there). */
u32 kpack_after_image(const char *path, u32 limit)
{
    u32 hdr[4], at;
    struct kpack_head ph;
    struct kpack_trailer t;
    if (kfile_read_at(path, 0, hdr, sizeof hdr, 0) != (int)sizeof hdr || hdr[2] < 24 || hdr[2] > limit)
        return 0;
    at = (hdr[2] + 3) & ~3u;
    if (at + sizeof ph + sizeof t > limit || kfile_read_at(path, at, &ph, sizeof ph, 0) != (int)sizeof ph
        || (ph.magic != KPACK_MAGIC && ph.magic != KPACK_ZMAGIC)        /* (a deflated one's bytes where a pack's
                                                   are: kmod.h's kpack_zhead) */
        || ph.bytes < sizeof ph || ph.bytes > limit - at - sizeof t
        || kfile_read_at(path, at + ph.bytes, &t, sizeof t, 0) != (int)sizeof t || t.magic != KPACK_TRAILER
        || t.off != at || t.len != ph.bytes)
        return 0;
    return at + ph.bytes + sizeof t;
}

static int try_file(const char *path, u32 stamp)
{
    struct kpack_trailer t;
    u32 size = 0, end;
    int n = kfile_read_at(path, 0, &t, 0, &size);
    if (n < 0 || size < sizeof t) {
        pack_why = n == KFILE_NONE ? "no-file" : "unreadable";
        return -1;
    }
    if (kfile_read_at(path, size - sizeof t, &t, sizeof t, 0) != (int)sizeof t) {
        pack_why = "unreadable";
        return -1;
    }
    if (t.magic != KPACK_TRAILER && (end = kpack_after_image(path, size)) != 0) {
        if (kfile_read_at(path, end - sizeof t, &t, sizeof t, 0) != (int)sizeof t) {
            pack_why = "unreadable";            /* (a received kernel's: its pack after its image) */
            return -1;
        }
        size = end;
    }
    if (kpack_trailer(&t, size, stamp, &pack_why) != 0)
        return -1;
    if (!(pack = kmalloc(t.len))) {
        pack_why = "no-memory";
        return -1;
    }
    if (kfile_read_at(path, t.off, pack, t.len, 0) != (int)t.len || kpack_adler(pack, t.len) != t.adler) {
        pack_why = "bad-pack";
        kfree(pack);
        pack = 0;
        return -1;
    }
    if (t.flags & KPACK_DEFLATED) {             /* (kpackz, 2026-12-18: stored deflated; unpacked here, the stored
                                                   copy, the window and the inflater's state let go after) */
        u32 raw = kpack_raw_size(pack, t.len);
        u8 *out = raw && raw <= 16u << 20 ? kmalloc(raw) : 0, *win = kmalloc(INFL_WINDOW);
        void *st = kmalloc(inflate_state_size());
        int r = out && win && st ? kpack_unpack(pack, t.len, out, raw, st, win, &pack_why) : -1;
        if (r != 0 && (!out || !win || !st))
            pack_why = raw ? "no-memory" : "bad-zhead";
        kfree(st);
        kfree(win);
        kfree(pack);
        pack = r == 0 ? out : 0;
        if (r != 0) {
            kfree(out);
            return -1;
        }
        t.len = raw;
    }
    if (kpack_check(pack, t.len, &pack_why) != 0) {
        if (!*pack_why || !strcmp(pack_why, ""))
            pack_why = "bad-pack";
        kfree(pack);
        pack = 0;
        return -1;
    }
    pack_len = t.len;
    return 0;
}

static const struct bootinfo *boot;
static volatile u8 net_later, net_selftest, net_tried;
static volatile u8 pack_read, net_done, sound_done, gfx_done;    /* (K4: the pack let go once both kinds have had their turn) */

static void read_pack(const struct bootinfo *bi);

/* The pack is read by a thread of its own: file I/O wants the scheduler running (the boot thread blocked in it on
   the bf6 profiles, 2026-12-16; starts.c's start count is read the same way). Then the loadable network cards'
   turn, if the start's built-in ones found none (kmod_net_later): its claim starts the network as main.c's would
   have. Then the pack let go (kmod_done). */
static void runner(void *arg)
{
    (void)arg;
    read_pack(boot);
    pack_read = 1;
    if (pack && boot && (boot->flags & BI_F_KMODLATE)) {   /* (K5b's test: as a slow PC's pack, past display.c's
                                                   two seconds: the boot desktop the CPU's until the module comes) */
        kprintf("GLOS-KMOD gfx turn held 8 s (/KMODLATE)\n");
        thread_sleep_until(timer_ticks() + 8u * 1024u);
    }
    if (pack && kmod_probe(KMOD_GFX) == 0)     /* (K5: the PC's own card family's 2D, linked and kept; its start
                                                   looks at PCI ids alone: gfxmod.h) */
        kprintf("GLOS-KMOD gfx family linked\n");
    mga_shim_attach();                          /* (K5c: the Matrox's table, if the module is the Matrox's) */
    own_gfx_settle();                           /* (K5a: its own modes' card found, here alone, before gfx_done) */
    gfx_done = 1;
    display_gfx_came();                         /* (K5a: a mode list made before: again, with the family's modes) */
    if (net_later) {
        if (nic_probe_own() == 0)
            net_card_late(net_selftest);
        else
            kprintf("GLOS-NET no-card (no driver claimed one, loadable ones included)\n");
        net_tried = 1;
    }
    net_done = 1;
    kmod_done();
}

/* (K4) The pack read (the mixer's turn, mixer.c's late, waits for it): 0, or -1 after ms. */
int kmod_wait_read(u32 ms)
{
    u32 t0 = timer_ticks();
    while (!pack_read && timer_ticks() - t0 < ms * 1024u / 1000u)
        thread_sleep_until(timer_ticks() + 64);
    if (!pack_read)                             /* (the probes after it find no pack: kmod_probe_range) */
        kprintf("GLOS-KMOD pack not read after %u ms: the loadable drivers left out of this turn\n", ms);
    return pack_read ? 0 : -1;
}

/* (K4) The sound cards' turn over (mixer.c): the pack let go if the network's is over too. */
void kmod_sound_done(void)
{
    sound_done = 1;
    if (net_done)
        kmod_done();
}

const struct bootinfo *boot_info(void) { return vm.bi; }

int kmod_gfx_over(void) { return gfx_done; }

/* (K5) The first linked driver of a kind's ops (a KMOD_GFX module's struct gfx_mod), or 0. */
const void *kmod_ops(u8 kind)
{
    u32 i;
    for (i = 0; i < nlinked; i++)
        if (linked[i].im.head->kind == kind)
            return linked[i].im.head->ops;
    return 0;
}

void kmod_init(const struct bootinfo *bi)
{
    boot = bi;
    thread_create("kmod", PRIO_NORMAL, runner, 0);
}

/* The loadable network cards' turn still to come (kmod's thread hasn't probed them yet): the start-up's waits for
   a card's address (lcon.c's start-up lines) wait for it too. */
int kmod_net_pending(void) { return net_later && !net_tried; }

u32 boot_flags(void) { return vm.bi->flags; }

/* main.c: no built-in network card claimed one: the loadable ones' turn comes in kmod's thread. */
void kmod_net_later(int selftest)
{
    net_selftest = (u8)(selftest != 0);
    net_later = 1;
}

static void read_pack(const struct bootinfo *bi)
{
    /* (the files a kernel starts as: the usual one, or another (BI_F_OTHERKERNEL): the one before, one tried
       (`glos kernel try`'s GLOSK.NEW) or received by the loader (GLOSK.RCV). The stamp picks this build's) */
    static const char *const names[2][4] = { { "GLOSK.BIN", "GLOSK.PRV", 0, 0 },
                                             { "GLOSK.RCV", "GLOSK.NEW", "GLOSK.PRV", "GLOSK.BIN" } };
    u32 stamp = _start[4] == 0x4D555341u ? _start[5] : 0, i, k, dir = 0;
    char path[96];
    for (i = 0; bi->cfg_path[i] && i < sizeof bi->cfg_path; i++)     /* GLOS's folder: GLOS.CFG's */
        if (bi->cfg_path[i] == '\\' || bi->cfg_path[i] == '/' || bi->cfg_path[i] == ':')
            dir = i + 1;
    for (k = 0; k < 4 && !pack; k++) {
        const char *name = names[(bi->flags & BI_F_OTHERKERNEL) ? 1 : 0][k];
        if (!name || dir + strlen(name) + 1 > sizeof path)
            break;
        memcpy(path, bi->cfg_path, dir);
        strcpy(path + dir, name);
        if (try_file(path, stamp) == 0) {
            ksnprintf(pack_from, sizeof pack_from, "%s", path);
            break;
        }
        if (!strcmp(pack_why, "other-build") || !strcmp(pack_why, "no-pack") || !strcmp(pack_why, "no-file"))
            continue;                           /* (another file may be ours) */
    }
    if (pack)
        kprintf("GLOS-KMOD pack file=%s drivers=%u bytes=%u stamp=%08x\n", pack_from,
                ((const struct kpack_head *)pack)->count, pack_len, stamp);
    else
        kprintf("GLOS-KMOD none why=%s stamp=%08x (no loadable drivers: their cards are left alone)\n", pack_why,
                stamp);
}

/* The drivers of a kind, in their order, linked and started until one claims (its start 0): that one kept, the ones
   before it let go. 0 when one claimed, -1 when none did (or there is no pack). */
int kmod_probe(u8 kind) { return kmod_probe_range(kind, 0, 255); }

/* ... those whose turn is lo to hi alone (K4: the mixer's chain has built-in cards between the loadable ones) */
/* (2026-12-30, K5c's gate: nfloppy-486dx2 and three others, GLOS-PANIC #PF in kmod_probe_range reading a pack entry,
   the panic before "GLOS-KMOD pack file=") The mixer's wait for the read (kmod_wait_read) had a bound, 5 s, and
   probed after it all the same: a 486 reading the pack from a floppy (larger with the Matrox's module) was still
   reading or unpacking it, pack the stored copy, and the probe walked that. So a probe has the pack only once it is
   read (pack_read). And counted while it walks it, so that its free (kmod_done, kmod_net_settled: other threads')
   waits for the last probe. */
static u32 pack_users;
static u8 pack_free_owed;

static void pack_free_now(const char *why);

static int pack_get(void)
{
    u32 f = irq_save();
    int ok = pack_read && pack != 0;
    if (ok)
        pack_users++;
    irq_restore(f);
    return ok;
}

static void pack_put(void)
{
    u32 f = irq_save();
    int last = !--pack_users && pack_free_owed;
    irq_restore(f);
    if (last)
        pack_free_now("(its last probe over)");
}

static int probe_range(u8 kind, u32 lo, u32 hi);

int kmod_probe_range(u8 kind, u32 lo, u32 hi)
{
    u32 i;
    int r;
    for (i = 0; i < nlinked; i++)               /* (linked already: its card claimed before, the network turned off
                                                   and on since; the pack may have gone) */
        if (linked[i].im.head->kind == kind && linked[i].im.head->order >= lo && linked[i].im.head->order <= hi
            && linked[i].im.head->start() == 0)
            return 0;
    if (!pack_get())
        return -1;
    r = probe_range(kind, lo, hi);
    pack_put();
    return r;
}

static int probe_range(u8 kind, u32 lo, u32 hi)
{
    const struct kpack_head *h = (const struct kpack_head *)pack;
    u32 order, i;
    for (order = lo; order <= hi && order < 256; order++)
        for (i = 0; i < h->count; i++) {
            const struct kpack_entry *e = kpack_entry(pack, i);
            struct kmod_image im;
            const char *why, *what;
            if (e->kind != kind || e->order != order)
                continue;
            if (nlinked == MAX_LINKED) {
                refuse(e->name, "too-many", "");
                return -1;
            }
            if (kmod_link(pack + e->off, e->len, resolve, alloc, 0, &im, &why, &what) != 0) {
                refuse(e->name, why, what);
                if (im.raw)
                    kfree(im.raw);
                continue;
            }
            if (im.head->kind != kind || strcmp(im.head->name, e->name)) {
                refuse(e->name, "header-differs", im.head->name);
                kfree(im.raw);
                continue;
            }
            if (im.head->start() == 0) {
                linked[nlinked].im = im;
                linked[nlinked++].claims = 1;
                kprintf("GLOS-KMOD linked name=%s kind=%u bytes=%u at=%08x\n", e->name, kind, im.size,
                        (u32)im.base);
                return 0;
            }
            kfree(im.raw);                      /* (its card isn't here: nothing of it is kept) */
        }
    return -1;
}

/* The start's choices made: the pack's memory freed, unless no network card is the kernel's yet and [net] card =
   usb (net.c's fallback probes the PC's own a minute or two later): then kept until kmod_net_settled. */
void kmod_done(void)
{
    if (!pack)
        return;
    if (!sound_done)                            /* (K4: the mixer's turn still to come, once GLOS.CFG is read) */
        return;
    if (!nic0 && (vm.bi->flags & BI_F_USBCARD)) {
        kprintf("GLOS-KMOD pack kept bytes=%u (the USB card's fallback may want a network driver)\n", pack_len);
        return;
    }
    pack_free_now("");
}

/* The pack freed now, or by its last probe if one is walking it */
static void pack_free_now(const char *why)
{
    u32 f = irq_save();
    u8 *p = (u8 *)pack;
    if (pack_users) {
        pack_free_owed = 1;
        irq_restore(f);
        return;
    }
    pack = 0;
    pack_free_owed = 0;
    irq_restore(f);
    if (!p)
        return;
    kfree(p);
    kprintf("GLOS-KMOD pack freed bytes=%u%s%s\n", pack_len, *why ? " " : "", why);
}

void kmod_net_settled(void)                     /* (net.c: the USB card has its address, or the fallback ran) */
{
    if (!pack)
        return;
    pack_free_now("(the network settled)");
}

/* glos kmod: the pack, what was linked, the last refusals. */
u32 kmod_stat(char *b, u32 max)
{
    u32 n = (u32)ksnprintf(b, max, "kmod pack=%s file=%s bytes=%u%s\n", pack || pack_from[0] ? "read" : "none",
                           pack_from[0] ? pack_from : "-", pack_len, pack ? " (kept)" : ""), i;
    if (!pack_from[0] && n < max)
        n += (u32)ksnprintf(b + n, max - n, "kmod why=%s\n", pack_why);
    for (i = 0; i < nlinked && n < max; i++)
        n += (u32)ksnprintf(b + n, max - n, "kmod linked name=%s kind=%u bytes=%u at=%08x\n",
                            linked[i].im.head->name, linked[i].im.head->kind, linked[i].im.size,
                            (u32)linked[i].im.base);
    for (i = 0; i < nrefused && i < 4 && n < max; i++)
        n += (u32)ksnprintf(b + n, max - n, "kmod refused %s\n", refused[i]);
    return n < max ? n : max;
}
