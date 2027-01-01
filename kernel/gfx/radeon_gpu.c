/* W2 (RetroGPU's docs/glwin-w2.md, agreed with DOS-GL 2026-12-18): a Radeon's part of the GPU lock (gpucard.h), for
 * windowed DOS-GL on the R300 to R500. G2: one VRAM heap for apps' blocks, the card's memory as its family measures
 * it (rg_vram_measure: display.c's vram_report) less the screen and every range RetroGPU's layer keeps for itself
 * (rg_vram_reserved: LAYER and NO_TARGET alike, never lent), inside one kernel window (DEV space, mapped once, kept)
 * through which a block's contents leave the card while it is another's (a session, a mode set) and come back after,
 * at the same offsets, as the Matrox's do (mga.c). Blocks are taken from the top, so a larger desktop mode later
 * doesn't run into them. G4: a take from a claimant settles the engine (rg_engine_settle: its CP stopped, never
 * drained for a claimant), a dead engine the claimant's to pay for, as a hang always was. */
#include <string.h>

#include "app.h"
#include "display.h"
#include "gfxmod.h"
#include "gpu.h"
#include "gpucard.h"
#include "io.h"
#include "kprintf.h"
#include "mm.h"
#include "present.h"
#include "mga/hal.h"
#include "rg/settle.h"
#include "timer.h"

#define OWN_APP    0x100u                       /* + an app's id: its blocks (as mga.c's) */
#define RG_BLOCKS  64
#define RG_WIN_MAX    (32u << 20)                  /* the kernel window's most: the DEV space it shares (40 MB) */

static struct {
    u8 up;                                      /* the desktop on the card now, its heap made */
    u8 desk;                                    /* the desktop's last mode was on it (a session may have it now) */
    struct radeon_gpu_desc c;                   /* the card, as display.c found it */
    struct gpu_card_info gi;
    mga_vram heap;                              /* [base, win_bytes) less the reserved ranges */
    u8 *win;                                    /* the card's first win_bytes, mapped for good at the first up */
    u32 win_bytes;
    u32 screen_off;                             /* (G5) the screen's offset in the card's memory */
    u32 taken;                                  /* (G5) the card taken (a mode set, a session) and given back: a count */
    volatile u32 claimant;                      /* (G6) windowed GL's claimant (its app's id), 0: none */
} r;

static struct rblk {
    u32 id;                                     /* the app's (0: a free entry) */
    u32 off, bytes;
    u32 *saved;                                 /* its pages' frames while the card is another's, or 0 */
} ab[RG_BLOCKS];

static void ab_drop(struct rblk *b)
{
    u32 i;
    if (b->saved) {
        for (i = 0; i < b->bytes >> 12; i++)
            if (b->saved[i])
                pmm_free(b->saved[i]);
        kfree(b->saved);
    }
    memset(b, 0, sizeof *b);
}

/* Apps' blocks reserved again at their offsets beside the new screen (W2, DOS-GL 12-19: not copied out at a take,
   their contents undefined after it; a block saved would be copied back). */
static void apps_in(void)
{
    u32 i, p, t0 = timer_ticks(), n_all = 0;
    for (i = 0; i < RG_BLOCKS; i++) {
        struct rblk *b = &ab[i];
        if (!b->id)
            continue;
        if (vram_reserve(&r.heap, b->off, b->bytes, OWN_APP + b->id) != 0) {
            kprintf("GLOS-RGPU vram-in app=%u at=%x bytes=%u lost=1\n", b->id, b->off, b->bytes);
            app_kill_id(b->id, "vram-lost");
            ab_drop(b);
            continue;
        }
        if (!b->saved)
            continue;
        for (p = 0; p < b->bytes >> 12 && b->saved[p]; p++) {
            u8 *k = kmap(b->saved[p]);
            memcpy(r.win + b->off + (p << 12), k, 4096);
            kunmap(k);
            pmm_free(b->saved[p]);
        }
        kfree(b->saved);
        b->saved = 0;
        kprintf("GLOS-RGPU vram-in app=%u at=%x bytes=%u\n", b->id, b->off, b->bytes);
        n_all += b->bytes;
    }
    if (n_all)
        kprintf("GLOS-RGPU vram-in total=%uKB ms=%u\n", n_all / 1024, (timer_ticks() - t0) * 1000u / 1024u);
}

void radeon_gpu_up(const struct radeon_gpu_desc *c, u32 phys, u32 pitch, u32 bpp, u32 height)
{
    u32 screen_off, base, end, i;
    if (r.up)
        radeon_gpu_down();
    if (!c->vram || phys < c->bar0 || phys - c->bar0 >= c->bar0_bytes)
        return;                                 /* (a size the family's means didn't give, or a screen elsewhere) */
    if (r.win && (c->bar0 != r.c.bar0 || c->device != r.c.device))
        return;                                 /* (another card than the window's: not this one's turn) */
    r.c = *c;
    if (!r.win) {                               /* (once: DEV space is taken for good, a bump at a time) */
        u32 want = c->vram < c->bar0_bytes ? c->vram : c->bar0_bytes;
        if (want > RG_WIN_MAX)
            want = RG_WIN_MAX;
        for (; want >= (4u << 20) && !(r.win = mm_dev_map(c->bar0, want)); want -= 4u << 20)
            ;
        r.win_bytes = r.win ? want : 0;
        kprintf("GLOS-RGPU window %uKB%s\n", r.win_bytes / 1024, r.win ? "" : ": no DEV space, no heap");
        if (!r.win)
            return;
    }
    screen_off = phys - c->bar0;
    r.screen_off = screen_off;
    base = (screen_off + pitch * height + 0xFFFFu) & ~0xFFFFu;  /* (64 KB past the screen's end) */
    end = r.win_bytes;
    if (base >= end) {
        kprintf("GLOS-RGPU heap none: the screen ends at %x, the window at %x\n", base, end);
        return;
    }
    vram_init(&r.heap, base, end);
    for (i = 0; i < (u32)c->nres; i++) {        /* (the layer's own ranges: never lent) */
        u32 a = c->res[i].off, z = c->res[i].off + c->res[i].bytes;
        if (z <= base || a >= end)
            continue;
        a = a < base ? base : a & ~0xFFFu;
        z = z > end ? end : (z + 0xFFFu) & ~0xFFFu;
        if (vram_reserve(&r.heap, a, z - a, 1) != 0)
            kprintf("GLOS-RGPU reserve at=%x bytes=%x refused\n", a, z - a);
    }
    if (!r.c.vendor)
        r.c.vendor = 0x1002;                    /* (W5: a description from before the field: a Radeon's) */
    r.gi.vendor = r.c.vendor, r.gi.device = c->device, r.gi.revision = c->revision;
    radeon_present_card.vendor = r.c.vendor;
    r.gi.vram = c->vram < c->bar0_bytes ? c->vram : c->bar0_bytes;  /* (DOS-GL's review (1): the card's memory as
                                                   measured, which DOS-GL places its cursor and PCIe table by; blocks
                                                   come from the window's heap within it) */
    r.gi.bpp = bpp, r.gi.fb_phys = c->bar0, r.gi.regs_phys = c->regs_phys, r.gi.regs_bytes = c->regs_bytes;
    r.gi.view_wc = c->vendor == 0x10DE;         /* (W3: DOS-GL's ask; the Radeon's and the others' views as before) */
    r.gi.option = r.gi.subsys = 0;
    radeon_present_card.regs_bytes = c->regs_bytes;
    apps_in();
    r.up = r.desk = 1;
    {
        u32 largest = 0, free = vram_free_bytes(&r.heap, &largest);
        kprintf("GLOS-RGPU up %04x heap=%x-%x free=%uKB largest=%uKB\n", c->device, base, end, free / 1024,
                largest / 1024);
    }
}

/* (G6, DOS-GL 12-19 (b)) Before a mode set, a session or GLOS's leaving: the engine taken through the lock first, so a
   claimant's turn ends at a safe point and the handover settles its CP (g_handover) before radeon_settle and the
   BIOS; the card down (info 0) so no app locks it again until the next desktop; apps' views out, their blocks out. */
void radeon_gpu_down(void)
{
    if (!r.up)
        return;
    gpu_take();
    r.up = 0;
    gpu_views_out();                            /* (apps touching their blocks now wait for the next desktop) */
    /* (DOS-GL 12-19) No copy out: a claimant's blocks keep their offsets, their contents undefined after the take
       (lost moves: DOS-GL's renew sends its state and textures again). The copy was 18 MB through the uncached
       window with interrupts off (a session's start). Its window isn't filled from the old front meanwhile. */
    if (r.claimant)
        present_front_drop(r.claimant);
    r.taken++;
    gpu_give();
}

void radeon_gpu_gone(void) { r.desk = 0; }

/* (W5, docs/glwin-w5.md: the SiS 6326's claimant is taken only at its BEGIN or END (and a kill, a release, an
   end): its back end has no lock check in its hot path, and a take mid-frame would leave the rest of the frame drawn
   with the session's 3D state. No take at a DOS call, a safe point or the second's fallback there.) */
int radeon_gpu_ring_claimant(u32 id) { return r.up && r.c.vendor == 0x1002 && id && r.claimant == id; }   /* (12-24) */

/* (12-24) The last deferred kill's app and how it was made, for the release line: kept here, since the app is off the
   apps' list by the time its release is said */
static u32 kill_id;
static const char *kill_note;
void radeon_gpu_kill_note(u32 id, const char *how) { kill_id = id, kill_note = how; }
int radeon_gpu_end_only(void) { return r.up && (r.c.vendor == 0x1039 || r.c.vendor == 0x10DE); }   /* (W3: NVIDIA's
                                                   back end never checks the lock in its hot code: DOS-GL) */

/* (W5: a Radeon's alone; the others' status registers aren't at 0E40h: 0 for them) */
u32 radeon_gpu_rbbm(void) { return r.c.regs && r.c.vendor == 0x1002 ? r.c.regs[0x0E40 / 4] : 0; }      /* (the desktop's mode on another card, or GLOS leaving) */

static const struct gpu_card_info *g_info(void) { return r.up ? &r.gi : 0; }

static int g_desktop(void) { return r.desk; }

static u32 drains;                              /* (the last take's drains that found it still busy, said with a settle) */

/* (DOS-GL 12-19) A dead or reset settle's state said: RBBM_STATUS now and an R500's reset steps
   (rg_settle_r500_status: before, after the units' reset, after the CP's, at its wait's end). */
static void say_settle(const char *when, int s, int reset)
{
    const u32 *r5 = rg_settle_r500_status;
    kprintf("GLOS-WARN rgpu-settle when=%s result=%s watchdog=%u rbbm=%08x r500=%08x,%08x,%08x,%08x drains=%u\n", when,
            s == RG_SETTLE_RESET ? "reset" : "dead", reset, radeon_gpu_rbbm(), r5[0], r5[1], r5[2], r5[3], drains);
}

/* (DOS-GL 12-19, as a switch-away's: display_card_drain) The engine taken from a claimant: what it queued drained
   first (rg_engine_drain, nothing written, ~1 s at most), the CP settled only if it's still busy after. */
static u32 pm2_out;                             /* (DOS-GL 12-29) words the last settle read out of a Permedia 2's
                                                   output FIFO: a killed program's Sync tag (RetroGPU e5f9cd2) */

static int take_from_claimant(void)
{
    int i, s;
    for (i = 0; i < 10 && rg_engine_drain(r.c.vendor, r.c.device, r.c.regs) == RG_SETTLE_DEAD; i++)
        ;
    drains = i;                                       /* (drained: the settle below finds it idle and only stops its CP) */
    s = rg_engine_settle(r.c.vendor, r.c.device, r.c.regs, r.c.bus_master);
    pm2_out = r.c.vendor == 0x104C || r.c.vendor == 0x3D3D ? rg_settle_pm2_out : 0;
    if (s == RG_SETTLE_RESET && (r.c.vendor == 0x104C || r.c.vendor == 0x3D3D) && display_pm2_reset_back() < 0)
        s = RG_SETTLE_DEAD;                     /* (W5: a Permedia 2's reset leaves MemConfig, BootAddress and the memory
                                                   clock at the chip's values: put back, or it is dead to us) */
    return s;
}

static int g_handover(int kernel, int reset, int from_app)
{
    int s;
    if (!from_app) {                            /* (G6: to the claimant from GLOS: the 2D module idle and detached, lent
                                                   from the claim on: rgdesk_lent_sync, a context that may wait) */
        if (!kernel && rgdesk_lent())
            rgdesk_lent_sync();
        if (!kernel && r.c.vendor == 0x1039)
            display_sis_seq(1);                 /* (W5: the claimant reaches no port: its sequencer set for it) */
        return 0;
    }
    if (!r.c.regs)
        return 0;
    s = take_from_claimant();
    if (s == RG_SETTLE_RESET || s == RG_SETTLE_DEAD)
        say_settle("handover", s, reset);
    if (pm2_out)                                /* (a word left: a program killed inside its Sync; read out now, so no
                                                   later Sync comes back one early) */
        kprintf("GLOS-DISPLAY 3dlabs out-fifo words=%u when=handover\n", pm2_out);
    if (!kernel && r.c.vendor == 0x1039 && s != RG_SETTLE_DEAD)
        display_sis_seq(1);                     /* (W5: an app's after another app's: set again after the settle) */
    if (kernel && r.c.vendor == 0x1039 && s != RG_SETTLE_DEAD)
        display_sis_seq(0);                     /* (W5, 12-21: taken for a session or a mode set: its 3D off, as at the
                                                   claim's end; set again at the give-back) */
    if (kernel && (r.c.vendor == 0x104C || r.c.vendor == 0x3D3D))
        display_pm2_pcicmd_back("take");        /* (12-24: a full-screen session or a mode set next: the VGA's ports
                                                   the card's again) */
    return s == RG_SETTLE_DEAD ? -1 : 0;
}

/* (W5, 2.44's DRAW_VRAM op 2) n bytes, aligned, ending by `below`, as high as fits there: the heap's free blocks
   searched (RetroGPU's vram.c has no bound of its own) and the place taken by vram_reserve. 0, or -1. */
static int alloc_below(u32 n, u32 align, u32 below, u32 owner, u32 *off)
{
    u32 lo, hi, top, at, best = 0;
    int k, found = 0;
    for (k = 0; k < r.heap.n; k++) {
        if (r.heap.b[k].owner)
            continue;
        lo = r.heap.b[k].off, hi = lo + r.heap.b[k].size;
        top = hi < below ? hi : below;
        if (top < lo + n)
            continue;
        at = (top - n) & ~(align - 1);
        if (at >= lo && (!found || at > best))
            best = at, found = 1;
    }
    if (!found || vram_reserve(&r.heap, best, n, owner) != 0)
        return -1;
    *off = best;
    return 0;
}

static int g_vram(u32 id, u32 min, u32 max, u32 align, int screen, u32 *off, u32 *bytes)
{
    u32 f, largest, n, i;
    u32 below = screen && r.c.vendor == 0x1039 ? 0x400000u : 0;   /* (W5: the SiS 6326's 2D engine and display
                                                   wrap at 4 MB, DOS-GL's sis_attach.c; its 3D reaches all 8) */
    int res = -1;
    min = (min + 4095) & ~4095u;
    max = max < min ? min : (max + 4095) & ~4095u;
    if (align < 4096)
        align = 4096;
    if (!min || (align & (align - 1)))
        return -1;
    f = irq_save();
    for (i = 0; i < RG_BLOCKS && ab[i].id; i++) ;
    if (r.up && i < RG_BLOCKS) {
        vram_free_bytes(&r.heap, &largest);
        for (n = max < (largest & ~4095u) ? max : largest & ~4095u; n >= min; n -= 4096)
            if ((below ? alloc_below(n, align, below, OWN_APP + id, off)
                 : vram_alloc(&r.heap, n, align, MGA_VRAM_TOP, OWN_APP + id, off)) == 0) {
                ab[i].id = id;
                ab[i].off = *off;
                ab[i].bytes = *bytes = n;
                res = 0;
                break;
            }
    }
    irq_restore(f);
    return res;
}

static u32 g_vram_free(u32 id, u32 off)
{
    u32 f = irq_save(), i, bytes = 0;
    for (i = 0; i < RG_BLOCKS; i++)
        if (ab[i].id == id && ab[i].off == off) {
            bytes = ab[i].bytes;
            if (r.up && !ab[i].saved)
                vram_free(&r.heap, off);
            ab_drop(&ab[i]);
            break;
        }
    irq_restore(f);
    return bytes;
}

static int g_block(u32 id, u32 off, u32 len, u32 *start, u32 *bytes)
{
    u32 i;
    for (i = 0; i < RG_BLOCKS; i++)
        if (ab[i].id == id && off >= ab[i].off && len <= ab[i].bytes && off - ab[i].off <= ab[i].bytes - len) {
            if (start)
                *start = ab[i].off;
            if (bytes)
                *bytes = ab[i].bytes;
            return 1;
        }
    return 0;
}

static int g_next(u32 id, u32 from, u32 *start, u32 *bytes)
{
    u32 i, best = 0xFFFFFFFFu;
    for (i = 0; i < RG_BLOCKS; i++)
        if (ab[i].id == id && ab[i].off >= from && ab[i].off < best) {
            best = ab[i].off;
            *bytes = ab[i].bytes;
        }
    *start = best;
    return best != 0xFFFFFFFFu;
}

static void g_gone(u32 id)
{
    u32 f = irq_save(), i;
    for (i = 0; i < RG_BLOCKS; i++)
        if (ab[i].id == id) {
            if (r.up && !ab[i].saved)
                vram_free(&r.heap, ab[i].off);
            ab_drop(&ab[i]);
        }
    irq_restore(f);
}

static u32 g_vram_size(void) { return r.gi.vram; }

/* (G6, DOS-GL 12-19 (c)) An app lets the card go or ends (gpu.c, before any of its blocks is freed, and before its
   machine's DOS memory, where its ring and write-backs live, goes): the engine settled if it had it last or holds the
   claim (its CP stopped: nothing of its own read or drawn into after), then a claim's end lends the engine back to
   the desktop's 2D module (rgdesk_unlend: attached again on its screen). */
static u32 settled_for;                         /* (the app whose program's end settled it: not again at its end) */
static int settled_how;                         /* ... and what rg_engine_settle said then */
/* (12-20, DOS-GL: t42pro's kill said settle=-1 and nothing else) The engine as the release found it, before its first
   drain (RBBM_STATUS, CP_RB_RPTR, CP_RB_WPTR, CP_CSQ_STAT: reads only), and RBBM_STATUS after the settle, said with
   the release line (its program's end is a trap's context: no line from there) */
static u32 rel_rbbm, rel_rptr, rel_wptr, rel_csq, rel_after, rel_drains, rel_pm2_out;

static void g_release(u32 id, int was_owner, int final)
{
    int mine = (was_owner || (id && id == r.claimant)) && r.c.regs, at_exit = settled_for == id && id;
    if (mine && !at_exit) {
        volatile u32 *R = r.c.regs;
        int radeon = r.c.vendor == 0x1002;      /* (W5: a Radeon's registers alone; other families' offsets are other
                                                   registers, and a read may not be harmless: 0 said for them) */
        rel_rbbm = radeon ? R[0x0E40 / 4] : 0, rel_rptr = radeon ? R[0x0710 / 4] : 0;
        rel_wptr = radeon ? R[0x0714 / 4] : 0, rel_csq = radeon ? R[0x07FC / 4] : 0;
        settled_how = take_from_claimant();
        rel_after = radeon ? R[0x0E40 / 4] : 0, rel_drains = drains, rel_pm2_out = pm2_out;
        settled_for = id;
        if (settled_how == RG_SETTLE_DEAD && final)
            say_settle("release", settled_how, 0);
    }
    if (!final)                                 /* (its program's end, a trap's context: no line from there) */
        return;
    if (mine) {                                 /* (said once, at the app's release or end: when, and what; the
                                                   Radeon's registers on a Radeon alone, DOS-GL's W3 lines 2027-01-01) */
        static const char *const how[] = { "idle", "drained", "reset" };
        char regs[96];
        regs[0] = 0;
        if (r.c.vendor == 0x1002)
            ksnprintf(regs, sizeof regs, " rbbm=%08x>%08x rptr=%x wptr=%x csq-stat=%08x", rel_rbbm, rel_after, rel_rptr,
                      rel_wptr, rel_csq);
        kprintf("GLOS-RGPU release app=%u vendor=%04x settle=%s%s%s%s%s drains=%u%s\n", id, r.c.vendor,
                settled_how >= 0 && settled_how <= 2 ? how[settled_how] : settled_how == RG_SETTLE_DEAD ? "dead" : "?",
                at_exit ? " at-exit" : "", id == r.claimant ? " claim-end" : "",
                kill_id == id && kill_note ? " kill=" : "", kill_id == id && kill_note ? kill_note : "", rel_drains,
                regs);
    }
    if (mine && rel_pm2_out)
        kprintf("GLOS-DISPLAY 3dlabs out-fifo words=%u when=release app=%u\n", rel_pm2_out, id);
    if (settled_for == id)
        settled_for = 0;
    if (id && id == r.claimant) {
        r.claimant = 0;
        if (r.c.vendor == 0x1039)
            display_sis_seq(0);                 /* (W5: settled above; its 3D off before the sis module attaches) */
        if (r.c.vendor == 0x104C || r.c.vendor == 0x3D3D)
            display_pm2_pcicmd_back("release"); /* (12-24: its I/O decode, dropped during the claim, back) */
        rgdesk_unlend();
    }
}

/* (DOS-GL's review (1)) The claimant's view also holds the card's reserved ranges (the PCIe GART table DOS-GL's cp.c
   writes, its cursor), mapped read-write into its view alone, never lent to anyone else. */
static int g_extra(u32 id, u32 k, u32 *start, u32 *bytes)
{
    u32 i, n = 0;
    if (!id || id != r.claimant || !r.up)
        return 0;
    if (r.c.vendor == 0x10DE) {                 /* (W3, DOS-GL: the back end reads VRAM's byte 0 before each PUT, a
                                                   flush of the card's writes; read-only: it's the desktop's screen) */
        if (k == 0) {
            *start = 0, *bytes = 4096;
            return 2;
        }
        k--;
    }
    for (i = 0; i < (u32)r.c.nres; i++) {
        u32 a = r.c.res[i].off & ~0xFFFu, z = (r.c.res[i].off + r.c.res[i].bytes + 0xFFFu) & ~0xFFFu;
        if (a >= r.gi.vram || z <= a)
            continue;
        if (z > r.gi.vram)
            z = r.gi.vram;
        if (n++ == k) {
            *start = a, *bytes = z - a;
            return 1;
        }
    }
    return 0;
}

const struct gpu_card radeon_gpu_card = { g_info, g_desktop, g_handover, g_vram, g_vram_free, g_block, g_next, g_gone,
                                          g_vram_size, g_release, g_extra };

/* ---- (G5) its part of windowed GL's present path (present.h) */

static int p_up(void) { return r.up; }
static void p_surface(u32 *offset) { *offset = r.screen_off; }
static u32 p_taken(void) { return r.taken; }
static int p_block(u32 app, u32 off, u32 len) { return g_block(app, off, len, 0, 0); }
static void *p_ptr(u32 off) { return r.win && off < r.win_bytes ? r.win + off : 0; }

static void p_lend(u32 app)                     /* (any context: present.c's, interrupts off) */
{
    if (app) {
        r.claimant = app;
        rgdesk_lend(app);                       /* (every 2D op the CPU's from now: the engine's detach waits for the
                                                   claimant's first turn, g_handover) */
        if (r.c.bus_master)                     /* (DOS-GL's review (2): the window's ring fetches; a BIOS or a dead
                                                   settle may have left it off) */
            r.c.bus_master(1);
    }                                           /* (0, the claim's end: its settle and the engine's return are
                                                   g_release's, from the claimant's own release or end) */
}

struct present_card radeon_present_card = { p_up, g_desktop, p_surface, p_taken, p_block, p_ptr, 0x1002, 0x8000,
                                            p_lend, rgdesk_lent, 1 };

int radeon_gpu_desk(void) { return r.desk; }
