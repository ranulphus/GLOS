/* MONITOR's Performance page (docs/v1/apps/task-manager.md, "Performance"): its parts in a list down the left, as
 * Windows 10's Task Manager has them, and the one chosen beside it: its graph over the last minute (a point a
 * second) or the last hour (a point each ten seconds: Show chooses), and its figures.
 *
 *   Processor    its use; what it is
 *   Memory       what is in use, by whom (SYS's STAT MEMORY): GLOS's own (its image, its heap, the rest of its
 *                own), the apps', DOS programs', the disk cache's (of what is free: it gives its own back); a bar
 *                of the parts, each named with its size
 *   Disk cache   its reads a second, found in it and read from the disk, and (2.38, statk2 fa3bdc19's
 *                cache_writes) its writes; the share found
 *   (a drive)    (2.38, STAT DRIVES' counters) each drive mounted (not a CD drive), "Disk C:": what was asked of it
 *                a second, read and written (bytes, and calls), over the last minute or hour; what it is, its disk,
 *                what it has had in all, its errors (in the error's colour while they rise). The drives are read
 *                only while the page shows; shown again, the seconds it was away are drawn at the average of that
 *                time (the counters say how much in all, not when), the hour's points so too
 *   (a network   each one GLOS has (STAT NETIFS: the card, the cable link while it is up), by its name: its bytes
 *   interface)   a second in and out; what it is, its MAC, address, gateway and DNS, its link (2.38: "Cable
 *                unplugged" in the error's colour where its driver reads its PHY and finds none), what it received
 *                (bytes, frames, errors, drops) and sent (bytes, frames, send errors), its ports and line
 *   Graphics     (stat kinds stage two, API 2.38's STAT GPU) the card's lock: its busy share (the time it was held
 *   card         between the two looks, held_total_ms), who has the card now (an app, GLOS's own drawing, nobody)
 *                and for how long, how many wait, its turns a second and in all, who had it last, the watchdog's
 *                limit and what it found (faults, turns over the limit, resets), the apps that asked for it. Its
 *                figures alone (no graph: it is read only while the page shows). Not listed on a GLOS that doesn't
 *                answer GPU.
 *
 * Every graph is fed each second whichever part shows, so that each has its minute and its hour when chosen; an
 * interface keeps its graphs (by its name and kind) while it is away (the cable's link down), a line at 0. The
 * graphics card's lock and the drives are read only while the page shows (a 486's time matters).
 *
 * "MONITOR span ..." and "MONITOR part ..." lines on stdout (the suite's). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "monitor.h"
#include "../shared/drives.h"

#define SAMPLES 60                      /* the last minute: a point a second */
#define HOUR_POINTS 360                 /* the last hour: a point ... */
#define HOUR_STEP 10000                 /* ... each ten seconds */
#define NETS 4                          /* interfaces kept, each with its graphs */
#define NET_ROWS 6
#define DISKS 8                         /* drives kept, each with its graphs (by its letter) */
#define DISK_ROWS 5
#define RISING_MS 5000                  /* errors shown rising so long after the last */

enum { P_CPU = 1, P_MEM, P_DISK, P_NET, P_GPU = P_NET + NETS, P_DRV };    /* a part's row (P_NET + n: the interface
                                           kept at n; P_DRV + n: the drive kept at n) */
enum { K_CPU, K_MEM, K_DISK, K_NET, K_GPU, K_DRV, PANELS };   /* the panels */
#define GPU_ROWS 8

static struct gui_widget *parts, *span;
static struct gui_widget *panel[PANELS], *gpu_val[GPU_ROWS];
static struct gui_widget *cpu_graph[2], *mem_graph[2], *disk_graph[2], *net_graph[NETS][2], *drv_graph[DISKS][2];
static struct gui_widget *cpu_val[2], *mem_text, *mem_view, *disk_val[4], *net_cap, *net_val[NET_ROWS];
static struct gui_widget *drv_cap, *drv_val[DISK_ROWS];
static int hour;                                /* Show: 1 the last hour */
static int shown_part = P_CPU, filling;
static char parts_sig[1024];

static struct glos_sys_system sys, last;
static struct glos_sys_memory mem, mem_last;
static int have_last, pct_now, cw_rate = -1;  /* (cw_rate: the cache's writes a second at the last look, 2.38) */
static unsigned rd_hits[SAMPLES], rd_misses[SAMPLES];   /* the cache's reads in each of the last minute's seconds */
static int rd_n, rd_at;

static struct net {
    struct glos_sys_netif n, was;               /* as it is, and at the look before */
    int used, listed;
    unsigned rx_rate, tx_rate;                  /* bytes a second, at the last look */
    unsigned h_rx, h_tx;                        /* where the hour's point being gathered began */
    int h_have;
} net[NETS];
static int net_order[NETS], nlisted;            /* the interfaces listed now, in GLOS's order */

static struct { unsigned at, busy, idle, hits, misses, writes; int have; } hour0;

static struct dsk {                             /* (2.38) a drive kept, by its letter */
    struct glos_sys_drive d, was;               /* as it is, and at the look before */
    int used, listed, present, have;            /* listed now; present at the look before; have: rates known */
    unsigned at, was_at;                        /* when d and was were read */
    unsigned rd_rate, wr_rate, calls;           /* bytes a second read and written, calls a second (the last look) */
    unsigned err_at;                            /* when its errors last rose */
    int rising;
    unsigned h_at, h_rkb, h_wkb;                /* the hour's point being gathered: from when, its KB then */
} dsk[DISKS];
static int dsk_order[DISKS], ndsk;              /* the drives listed now, by their letters */
static unsigned dsk_read_at;

static struct glos_sys_gpu gpu, gpu_was;        /* (2.38) the card's lock, as read now and at the look before */
static int gpu_known;                           /* GPU answered at the last look */
static unsigned gpu_at, gpu_was_at, gpu_holder_said = 0xFFFFFFFEu;      /* (the holder last said on stdout: FFFFFFFEh
                                                   none yet) */

static int per_second(unsigned d, unsigned ms)
{
    return ms ? (int)(((unsigned long long)d * 1000 + ms / 2) / ms) : (int)d;
}

/* ---- memory */

static const struct { const char *name; unsigned rgb; } mparts[7] = {
    { GUI_N("Kernel"), 0x9030B0u }, { GUI_N("Heap"), 0xD04020u }, { GUI_N("Apps"), 0x2060D0u },
    { GUI_N("DOS"), 0xC08000u }, { GUI_N("Other"), 0x808080u }, { GUI_N("Cache"), 0x20A040u },
    { GUI_N("Free"), GFX_NONE } };

/* Memory in its parts: GLOS's image, its heap, the apps', DOS programs', the rest of what is used (GLOS's other
   own: page tables, buffers), the disk cache's (of what is free) and the free. Each part is no more than what is
   left of the used (or the free) after those before it. */
static void mem_parts(unsigned kb[7])
{
    unsigned used = mem.total_kb > mem.free_kb ? mem.total_kb - mem.free_kb : 0, left = used, k;
    const unsigned whose[4] = { mem.kernel_kb, mem.heap_kb, mem.apps_kb, mem.dos_kb };
    for (k = 0; k < 4; k++) {
        kb[k] = whose[k] < left ? whose[k] : left;
        left -= kb[k];
    }
    kb[4] = left;
    kb[5] = mem.cache_kb < mem.free_kb ? mem.cache_kb : mem.free_kb;
    kb[6] = mem.free_kb - kb[5];
}

/* The memory graph's series: GLOS's own (its image, heap and other), the apps', DOS programs', the disk cache's. */
static void mem_values(int v[4])
{
    unsigned kb[7];
    mem_parts(kb);
    v[0] = (int)(kb[0] + kb[1] + kb[4]), v[1] = (int)kb[2], v[2] = (int)kb[3], v[3] = (int)kb[5];
}

/* Under the bar, each part named with its size, as many to a line as fit the width w from x0 (drawn when s isn't
   NULL): the lines they take. */
static int mem_names(struct gfx_surface *s, int x0, int y, int w)
{
    struct gfx_rect sw;
    unsigned kb[7];
    int k, lx = x0, lines = 1;
    char t[48], v[16];
    mem_parts(kb);
    for (k = 0; k < 7; k++) {
        int iw;
        mon_kb(v, sizeof v, kb[k]);
        snprintf(t, sizeof t, "%s %s", GUI_T(mparts[k].name), v);
        iw = 11 + gui_text_w(gui_font, t);
        if (lx > x0 && lx + iw > x0 + w)        /* (the large text, a narrow window: the rest on another line) */
            lx = x0, y += gui_font->height, lines++;
        if (s) {
            sw.x = lx, sw.y = y + (gui_font->height - 8) / 2, sw.w = 8, sw.h = 8;
            if (mparts[k].rgb != GFX_NONE)
                gfx_fill(s, sw.x, sw.y, sw.w, sw.h, mparts[k].rgb);
            else
                gui_draw_field(s, &sw, 1);
            gfx_text(s, lx + 11, y, gui_font, t, -1, GUI_TEXT);
        }
        lx += iw + 14;
    }
    return lines;
}

/* A bar of the parts, each in its colour (the free one the bar's own ground), and their names under it. */
static void mem_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct gfx_rect bar = w->r;
    unsigned kb[7], all = 0;
    int k, x;
    mem_parts(kb);
    for (k = 0; k < 7; k++)
        all += kb[k];
    bar.h = 14;
    gui_draw_field(s, &bar, 1);
    for (k = 0, x = bar.x + 1; k < 6 && all; k++) {
        int wk = (int)((unsigned long long)kb[k] * (unsigned)(bar.w - 2) / all);
        gfx_fill(s, x, bar.y + 1, wk, bar.h - 2, mparts[k].rgb);
        x += wk;
    }
    mem_names(s, w->r.x, bar.y + bar.h + 3, w->r.w);
}

/* The bar's height and its names' lines, for the width it has now (a look each second: a theme's text, the window
   sized). */
static void mem_height(void)
{
    int h = 14 + 3 + mem_names(NULL, 0, 0, mem_view->r.w > 0 ? mem_view->r.w : 10000) * gui_font->height;
    if (mem_view->ph != h)
        gui_size(mem_view, 0, h);
}

/* ---- the disk cache */

/* The reads found, and all, over the minute's seconds kept. */
static void minute_reads(unsigned *found, unsigned *all)
{
    int i;
    *found = *all = 0;
    for (i = 0; i < rd_n; i++)
        *found += rd_hits[i], *all += rd_hits[i] + rd_misses[i];
}

/* "97%" of found in all, or "-" with none. */
static void share_text(char *b, size_t room, unsigned found, unsigned all)
{
    if (all)
        snprintf(b, room, "%u%%", (unsigned)((unsigned long long)found * 100 / all));
    else
        snprintf(b, room, "-");
}

/* ---- the network's interfaces */

/* The interfaces GLOS has now, each to the place it is kept at (by its name and kind: a new one takes a free
   place; past NETS, the rest aren't shown). */
static void read_nets(void)
{
    static struct glos_sys_netif got[NETS * 2];
    int n = mon_records(GLOS_STAT_NETIFS, got, sizeof got[0], NETS * 2), i, k;
    for (k = 0; k < NETS; k++)
        net[k].listed = 0;
    nlisted = 0;
    for (i = 0; i < n; i++) {
        got[i].name[sizeof got[i].name - 1] = 0;
        for (k = 0; k < NETS; k++)
            if (net[k].used && net[k].n.kind == got[i].kind && !strcmp(net[k].n.name, got[i].name))
                break;
        if (k == NETS)
            for (k = 0; k < NETS && net[k].used; k++)
                ;
        if (k == NETS || net[k].listed)
            continue;
        if (!net[k].used) {
            memset(&net[k], 0, sizeof net[k]);
            net[k].used = 1;
            printf("MONITOR has interface %s\n", got[i].name);
            fflush(stdout);
        }
        net[k].was = net[k].n;
        net[k].n = got[i];
        net[k].listed = 1;
        net_order[nlisted++] = k;
    }
}

/* (2.38) A card whose driver reads its PHY and found no link: its cable is out (a cable link's own record isn't
   there while it is down). */
static int unplugged(const struct net *e)
{
    return e->listed && e->n.kind != GLOS_NETIF_CABLE && MON_HAS(struct glos_sys_netif, &e->n, link)
           && e->n.link == GLOS_LINK_DOWN;
}

static const char *net_kind(const struct glos_sys_netif *n)
{
    return n->kind == GLOS_NETIF_CARD ? GUI_T("Network card") : n->kind == GLOS_NETIF_USB ? GUI_T("USB adapter")
         : n->kind == GLOS_NETIF_CABLE ? GUI_T("Cable link") : GUI_T("Other");
}

/* A mask's bits, if it is a run of them from the top (else -1). */
static int mask_bits(unsigned mask)
{
    unsigned host = (mask & 255) << 24 | (mask >> 8 & 255) << 16 | (mask >> 16 & 255) << 8 | mask >> 24;
    int b = 0;
    while (b < 32 && host & 0x80000000u >> b)
        b++;
    return b == 32 || !(host << b) ? b : -1;
}

/* The chosen interface's figures, in its rows. */
static void net_figures(int k)
{
    const struct glos_sys_netif *n = &net[k].n;
    char t[NET_ROWS][96], a[20], b[20], c[20];
    struct gui_style *st;
    size_t m;
    int i;
    snprintf(t[0], sizeof t[0], "%s", net_kind(n));
    if (n->kind != GLOS_NETIF_CABLE && (n->mac[0] | n->mac[1] | n->mac[2] | n->mac[3] | n->mac[4] | n->mac[5])) {
        m = strlen(t[0]);
        snprintf(t[0] + m, sizeof t[0] - m, GUI_T(", MAC %02X:%02X:%02X:%02X:%02X:%02X"), n->mac[0], n->mac[1],
                 n->mac[2], n->mac[3], n->mac[4], n->mac[5]);
    }
    if (n->ip) {
        int bits = mask_bits(n->mask);
        mon_ip(a, sizeof a, n->ip);
        if (bits >= 0)
            snprintf(t[1], sizeof t[1], "%s/%d", a, bits);
        else
            mon_ip(b, sizeof b, n->mask), snprintf(t[1], sizeof t[1], GUI_T("%s, mask %s"), a, b);
        if (n->gateway) {
            mon_ip(c, sizeof c, n->gateway);
            m = strlen(t[1]), snprintf(t[1] + m, sizeof t[1] - m, GUI_T("; gateway %s"), c);
        }
        if (n->dns) {
            mon_ip(c, sizeof c, n->dns);
            m = strlen(t[1]), snprintf(t[1] + m, sizeof t[1] - m, GUI_T("; DNS %s"), c);
        }
    } else {
        snprintf(t[1], sizeof t[1], "%s", GUI_T("none yet"));
    }
    snprintf(t[2], sizeof t[2], "%s", net[k].listed && n->up ? GUI_T("Up") : GUI_T("Down"));
    if (unplugged(&net[k]))                     /* (2.38: its driver read its PHY: no cable) */
        snprintf(t[2], sizeof t[2], "%s", GUI_T("Cable unplugged"));
    else if (net[k].listed && n->up && (n->speed || n->duplex == 1 || n->duplex == 2)) {
        m = strlen(t[2]);
        if (n->speed)
            m += (size_t)snprintf(t[2] + m, sizeof t[2] - m, GUI_T(", %u Mbit/s"), n->speed);
        if (n->duplex == 1 || n->duplex == 2)
            snprintf(t[2] + m, sizeof t[2] - m, "%s", n->duplex == 2 ? GUI_T(", full duplex") : GUI_T(", half duplex"));
    }
    mon_bytes(a, sizeof a, n->rx_bytes);
    m = (size_t)snprintf(t[3], sizeof t[3], n->rx_frames == 1 ? GUI_T("%s, %u frame") : GUI_T("%s, %u frames"), a,
                         n->rx_frames);
    snprintf(t[3] + m, sizeof t[3] - m, GUI_T("; %u errors, %u dropped"), n->rx_errors, n->drops);
    mon_bytes(a, sizeof a, n->tx_bytes);
    m = (size_t)snprintf(t[4], sizeof t[4], n->tx_frames == 1 ? GUI_T("%s, %u frame") : GUI_T("%s, %u frames"), a,
                         n->tx_frames);
    if (n->tx_errors || MON_HAS(struct glos_sys_netif, n, link))       /* (2.38 counts them: always said) */
        snprintf(t[4] + m, sizeof t[4] - m, GUI_T("; %u errors"), n->tx_errors);
    if (n->io && n->irq != 0xFF)
        snprintf(t[5], sizeof t[5], GUI_T("I/O %Xh, IRQ %u"), n->io, n->irq);
    else if (n->io)
        snprintf(t[5], sizeof t[5], GUI_T("I/O %Xh, polled"), n->io);
    else if (n->irq != 0xFF)
        snprintf(t[5], sizeof t[5], GUI_T("IRQ %u"), n->irq);
    else
        snprintf(t[5], sizeof t[5], "-");
    for (i = 0; i < NET_ROWS; i++)
        if (strcmp(gui_get_text(net_val[i]), t[i]))
            gui_set_text(net_val[i], t[i]);
    if ((st = gui_own_style(net_val[2])) != NULL)       /* (unplugged: in the error's colour) */
        gui_style_colour(st, GLOS_ROLE_FACE_TEXT, unplugged(&net[k]) ? GUI_STYLE_ROLE(GLOS_ROLE_ERROR) : GFX_NONE);
    snprintf(t[0], sizeof t[0], GUI_T("%s: bytes a second in and out:"), n->name);
    if (strcmp(gui_get_text(net_cap), t[0]))
        gui_set_text(net_cap, t[0]);
}

/* ---- (2.38) the graphics card's lock */

/* A time in words: "15 ms", "2.5 s", "3 min 20 s". */
static void ms_text(char *b, size_t room, unsigned ms)
{
    if (ms < 1000)
        snprintf(b, room, GUI_T("%u ms"), ms);
    else if (ms < 60000)
        snprintf(b, room, GUI_T("%u.%u s"), ms / 1000, ms % 1000 / 100);
    else
        snprintf(b, room, GUI_T("%u min %u s"), ms / 60000, ms / 1000 % 60);
}

/* Whose a holder is: an app's name ("App 7" where PROGRAMS hasn't it), "GLOS" (FFFFFFFFh: the kernel's HAL),
   "Nobody" (0). */
static void holder_text(char *b, size_t room, unsigned who)
{
    const char *n;
    if (!who)
        snprintf(b, room, "%s", GUI_T("Nobody"));
    else if (who == 0xFFFFFFFFu)
        snprintf(b, room, "%s", GUI_T("GLOS"));
    else if ((n = mon_app_name(who)) != NULL)
        snprintf(b, room, "%s", n);
    else
        snprintf(b, room, GUI_T("App %u"), who);
}

/* The lock read again (the page shows): known or not; its turns a second from the look before. */
static void gpu_read(void)
{
    unsigned now = glos_ticks();
    if (gpu_at && now - gpu_at < 500)           /* (shown again within half a second of a look: as it was) */
        return;
    gpu_was = gpu, gpu_was_at = gpu_known ? gpu_at : 0;
    gpu_known = mon_records(GLOS_STAT_GPU, &gpu, sizeof gpu, 1) == 1;
    gpu_at = now ? now : 1;
    if (gpu_known && gpu.holder != gpu_holder_said) {
        char h[24];
        holder_text(h, sizeof h, gpu.holder);
        gpu_holder_said = gpu.holder;
        printf("MONITOR gpu held by %s\n", h);
        fflush(stdout);
    }
}

static int gpu_rate(unsigned *turns)            /* its turns a second since the look before: 1, or 0 not known */
{
    unsigned dt = gpu_at - gpu_was_at;
    if (!gpu_known || !gpu_was_at || !dt)
        return 0;
    *turns = (unsigned)((unsigned long long)(gpu.turns - gpu_was.turns) * 1000 / dt);
    return 1;
}

/* Its busy share since the look before, in percent (the time held in all, held_total_ms, grown over the time
   between): 1, or 0 not known (the look before, or a record without it: 2.38 before statk2 grew it). */
static int gpu_busy(unsigned *pct)
{
    unsigned dt = gpu_at - gpu_was_at;
    if (!gpu_known || !gpu_was_at || !dt || !MON_HAS(struct glos_sys_gpu, &gpu, held_total_ms))
        return 0;
    *pct = (unsigned)((unsigned long long)(gpu.held_total_ms - gpu_was.held_total_ms) * 100 / dt);
    if (*pct > 100)
        *pct = 100;
    return 1;
}

static void gpu_figures(void)
{
    char t[GPU_ROWS][96], a[24], b[24];
    unsigned turns, pct;
    int i;
    if (gpu_busy(&pct))                         /* (the card held so much of the time since the look before) */
        snprintf(t[0], sizeof t[0], GUI_T("%u%% of the time since the look before"), pct);
    else if (MON_HAS(struct glos_sys_gpu, &gpu, held_total_ms))
        snprintf(t[0], sizeof t[0], "-");
    else
        snprintf(t[0], sizeof t[0], "%s", GUI_T("This GLOS doesn't say"));
    holder_text(a, sizeof a, gpu.holder);
    if (gpu.holder) {
        ms_text(b, sizeof b, gpu.held_ms);
        snprintf(t[1], sizeof t[1], gpu.holder == 0xFFFFFFFFu ? GUI_T("%s (its own drawing), for %s")
                                                             : GUI_T("%s, for %s"), a, b);
    } else {
        snprintf(t[1], sizeof t[1], "%s", a);
    }
    snprintf(t[2], sizeof t[2], gpu.waiting == 0 ? GUI_T("No app") : gpu.waiting == 1 ? GUI_T("%u app")
                                                                                     : GUI_T("%u apps"), gpu.waiting);
    if (gpu_rate(&turns))
        snprintf(t[3], sizeof t[3], GUI_T("%u a second; %u since GLOS started"), turns, gpu.turns);
    else
        snprintf(t[3], sizeof t[3], GUI_T("%u since GLOS started"), gpu.turns);
    holder_text(t[4], sizeof t[4], gpu.last);
    if (gpu.limit_ms)
        snprintf(t[5], sizeof t[5], GUI_T("A turn %u.%u s at most"), gpu.limit_ms / 1000, gpu.limit_ms % 1000 / 100);
    else
        snprintf(t[5], sizeof t[5], "%s", GUI_T("Off: a turn may take as long as it likes"));
    snprintf(t[6], sizeof t[6], GUI_T("%u %s, %u %s over the limit, %u %s"), gpu.faults,
             gpu.faults == 1 ? GUI_T("fault") : GUI_T("faults"), gpu.watchdogs,
             gpu.watchdogs == 1 ? GUI_T("turn") : GUI_T("turns"), gpu.hangs, gpu.hangs == 1 ? GUI_T("reset")
                                                                                         : GUI_T("resets"));
    snprintf(t[7], sizeof t[7], "%u", gpu.apps);
    for (i = 0; i < GPU_ROWS; i++)
        if (strcmp(gui_get_text(gpu_val[i]), t[i]))
            gui_set_text(gpu_val[i], t[i]);
}

/* ---- (2.38) the drives */

/* Each second's (or for the time since the look before: each second of it, the same) rates, into the minute's
   graph; the hour's points of ten seconds as they are passed. Counts that went back (a disk mounted again counts
   from 0) give no rates. */
static void disk_rates(int k)
{
    struct dsk *e = &dsk[k];
    unsigned dt = e->at - e->was_at, n, hd;
    int v[2];
    e->rd_rate = e->wr_rate = e->calls = 0;
    if (!e->present || !dt || e->d.reads - e->was.reads > 0x7FFFFFFFu || e->d.writes - e->was.writes > 0x7FFFFFFFu) {
        e->have = 0, e->rising = 0;
        e->h_at = e->at, e->h_rkb = e->d.read_kb, e->h_wkb = e->d.write_kb;
        return;
    }
    e->have = 1;
    e->rd_rate = (unsigned)((unsigned long long)(e->d.read_kb - e->was.read_kb) * 1024000 / dt);
    e->wr_rate = (unsigned)((unsigned long long)(e->d.write_kb - e->was.write_kb) * 1024000 / dt);
    e->calls = (unsigned)((unsigned long long)(e->d.reads - e->was.reads + e->d.writes - e->was.writes) * 1000 / dt);
    v[0] = (int)(e->rd_rate / 1024), v[1] = (int)(e->wr_rate / 1024);  /* (the graphs in KB a second) */
    n = (dt + 500) / 1000;                      /* (a look a second: one point; after a gap, its seconds) */
    for (n = n < 1 ? 1 : n > SAMPLES ? SAMPLES : n; n > 0; n--)
        gui_graph_add(drv_graph[k][0], v);
    if ((hd = e->at - e->h_at) >= HOUR_STEP) {
        v[0] = (int)((unsigned long long)(e->d.read_kb - e->h_rkb) * 1000 / hd);
        v[1] = (int)((unsigned long long)(e->d.write_kb - e->h_wkb) * 1000 / hd);
        for (n = hd / HOUR_STEP < HOUR_POINTS ? hd / HOUR_STEP : HOUR_POINTS; n > 0; n--)
            gui_graph_add(drv_graph[k][1], v);
        e->h_at = e->at, e->h_rkb = e->d.read_kb, e->h_wkb = e->d.write_kb;
    }
    if (e->d.errors != e->was.errors) {         /* (more since the look before: rising) */
        if (!e->rising) {
            printf("MONITOR disk %c: errors rising\n", (char)e->d.letter);
            fflush(stdout);
        }
        e->err_at = e->at, e->rising = 1;
    } else if (e->rising && e->at - e->err_at >= RISING_MS) {
        e->rising = 0;
    }
}

/* The drives mounted now (STAT DRIVES' records with 2.38's counters; not a CD drive's, whose are 0), each to the
   place it is kept at by its letter (a new one takes a free place; past DISKS, the rest aren't shown); read while
   the page shows (again within half a second of the last look: as it was). */
static void read_disks(void)
{
    static struct glos_sys_drive got[32];
    unsigned now = glos_ticks();
    int n, i, k;
    if (dsk_read_at && now - dsk_read_at < 500)
        return;
    dsk_read_at = now ? now : 1;
    n = mon_records(GLOS_STAT_DRIVES, got, sizeof got[0], 32);
    for (k = 0; k < DISKS; k++)
        dsk[k].listed = 0;
    ndsk = 0;
    for (i = 0; i < n; i++) {
        const struct glos_sys_drive *r = &got[i];
        if (!r->letter || !(r->flags & GLOS_DRVS_MOUNTED) || r->kind == GLOS_DRIVE_CD
            || !MON_HAS(struct glos_sys_drive, r, errors))
            continue;
        for (k = 0; k < DISKS && !(dsk[k].used && dsk[k].d.letter == r->letter); k++)
            ;
        if (k == DISKS)
            for (k = 0; k < DISKS && dsk[k].used; k++)
                ;
        if (k == DISKS || dsk[k].listed)
            continue;
        if (!dsk[k].used) {
            memset(&dsk[k], 0, sizeof dsk[k]);
            dsk[k].used = 1;
            printf("MONITOR has disk %c:\n", (char)r->letter);
            fflush(stdout);
        }
        dsk[k].was = dsk[k].d, dsk[k].was_at = dsk[k].at;
        dsk[k].d = *r, dsk[k].at = dsk_read_at, dsk[k].listed = 1;
        dsk[k].d.label[sizeof dsk[k].d.label - 1] = dsk[k].d.device[sizeof dsk[k].d.device - 1] = 0;
        disk_rates(k);
        dsk[k].present = 1;
        dsk_order[ndsk++] = k;
    }
    for (k = 0; k < DISKS; k++)                 /* (a drive away: no counts to go on from when it is back) */
        if (dsk[k].used && !dsk[k].listed)
            dsk[k].present = 0, dsk[k].rising = 0;
}

static void disk_figures(int k)
{
    const struct dsk *e = &dsk[k];
    const struct glos_sys_drive *r = &e->d;
    const char *since = r->bus == GLOS_BUS_USB ? GUI_T("since it was mounted") : GUI_T("since GLOS started");
    char t[DISK_ROWS][120], a[48], b[24], c[24];
    struct gui_style *st;
    int i;
    drv_name(r, a, sizeof a);
    if (r->device[0])
        snprintf(t[0], sizeof t[0], GUI_T("%s, on %s"), a, r->device);
    else
        snprintf(t[0], sizeof t[0], "%s", a);
    drv_about(r, t[1], sizeof t[1]);
    mon_rate(b, sizeof b, e->rd_rate);
    mon_kb(c, sizeof c, r->read_kb);
    if (e->have)
        snprintf(t[2], sizeof t[2], GUI_T("%s; %u calls, %s %s"), b, r->reads, c, since);
    else
        snprintf(t[2], sizeof t[2], GUI_T("%u calls, %s %s"), r->reads, c, since);
    mon_rate(b, sizeof b, e->wr_rate);
    mon_kb(c, sizeof c, r->write_kb);
    if (e->have)
        snprintf(t[3], sizeof t[3], GUI_T("%s; %u calls, %s %s"), b, r->writes, c, since);
    else
        snprintf(t[3], sizeof t[3], GUI_T("%u calls, %s %s"), r->writes, c, since);
    snprintf(t[4], sizeof t[4], e->rising ? GUI_T("%u %s, more since the look before") : GUI_T("%u %s"), r->errors,
             since);
    for (i = 0; i < DISK_ROWS; i++)
        if (strcmp(gui_get_text(drv_val[i]), t[i]))
            gui_set_text(drv_val[i], t[i]);
    if ((st = gui_own_style(drv_val[4])) != NULL)       /* (rising: in the error's colour) */
        gui_style_colour(st, GLOS_ROLE_FACE_TEXT, e->rising ? GUI_STYLE_ROLE(GLOS_ROLE_ERROR) : GFX_NONE);
    snprintf(t[0], sizeof t[0], GUI_T("%c: KB a second read and written, as asked of it:"), (char)r->letter);
    if (strcmp(gui_get_text(drv_cap), t[0]))
        gui_set_text(drv_cap, t[0]);
}

/* ---- the parts */

static void show_graphs(void)
{
    int h, k;
    for (h = 0; h < 2; h++) {
        gui_visible(cpu_graph[h], h == hour);
        gui_visible(mem_graph[h], h == hour);
        gui_visible(disk_graph[h], h == hour);
        for (k = 0; k < NETS; k++)
            gui_visible(net_graph[k][h], h == hour && shown_part == P_NET + k);
        for (k = 0; k < DISKS; k++)
            gui_visible(drv_graph[k][h], h == hour && shown_part == P_DRV + k);
    }
}

/* The figures of the part shown. */
static void figures(void)
{
    char t[4][96], a[16], b[16];
    unsigned found, all;
    int i;
    if (shown_part == P_CPU) {
        snprintf(t[0], sizeof t[0], "%d%%", pct_now);
        if (sys.cpu_name[0] && sys.cpu_mhz)
            snprintf(t[1], sizeof t[1], GUI_T("%s, %u MHz"), sys.cpu_name, sys.cpu_mhz);
        else
            snprintf(t[1], sizeof t[1], "%s", sys.cpu_name[0] ? sys.cpu_name : sys.cpu_family == 4 ? "486"
                     : sys.cpu_family == 5 ? "Pentium" : "Pentium Pro or later");
        for (i = 0; i < 2; i++)
            if (strcmp(gui_get_text(cpu_val[i]), t[i]))
                gui_set_text(cpu_val[i], t[i]);
    } else if (shown_part == P_MEM) {
        mon_kb(a, sizeof a, mem.total_kb - mem.free_kb);
        mon_kb(b, sizeof b, mem.total_kb);
        snprintf(t[0], sizeof t[0], GUI_T("%s of %s used"), a, b);
        if (strcmp(gui_get_text(mem_text), t[0]))
            gui_set_text(mem_text, t[0]);
        gui_damage(mem_view);
        mem_height();
    } else if (shown_part == P_DISK) {
        mon_kb(t[0], sizeof t[0], mem.cache_kb);
        all = mem.cache_hits + mem.cache_misses;
        share_text(a, sizeof a, mem.cache_hits, all);
        snprintf(t[1], sizeof t[1], all == 1 ? GUI_T("%s of %u read since GLOS started")
                                             : GUI_T("%s of %u reads since GLOS started"), a, all);
        minute_reads(&found, &all);
        share_text(a, sizeof a, found, all);
        if (all)
            snprintf(t[2], sizeof t[2], all == 1 ? GUI_T("%s of %u read") : GUI_T("%s of %u reads"), a, all);
        else
            snprintf(t[2], sizeof t[2], "%s", GUI_T("no reads"));
        if (!MON_HAS(struct glos_sys_memory, &mem, cache_writes))      /* (2.38, fa3bdc19) */
            snprintf(t[3], sizeof t[3], "%s", GUI_T("This GLOS doesn't say"));
        else if (cw_rate >= 0)
            snprintf(t[3], sizeof t[3], GUI_T("%d a second; %u since GLOS started"), cw_rate, mem.cache_writes);
        else
            snprintf(t[3], sizeof t[3], GUI_T("%u since GLOS started"), mem.cache_writes);
        for (i = 0; i < 4; i++)
            if (strcmp(gui_get_text(disk_val[i]), t[i]))
                gui_set_text(disk_val[i], t[i]);
    } else if (shown_part >= P_NET && shown_part < P_NET + NETS) {
        net_figures(shown_part - P_NET);
    } else if (shown_part == P_GPU && gpu_known) {
        gpu_figures();
    } else if (shown_part >= P_DRV && shown_part < P_DRV + DISKS) {
        disk_figures(shown_part - P_DRV);
    }
}

/* The part chosen shown: its panel (an interface's graphs among the network's), its figures. */
static void show_part(int p)
{
    int k = p >= P_DRV ? K_DRV : p == P_GPU ? K_GPU : p >= P_NET ? K_NET : p - P_CPU, i;
    shown_part = p;
    for (i = 0; i < PANELS; i++)
        gui_visible(panel[i], i == k);
    show_graphs();
    figures();
}

/* The parts drawn as Windows 10's Task Manager has them (gui_owner_draw, the parity plan's S5): each in two lines, its
   name and its figure under it, beside a level meter of its share (the processor's use, the memory used, the cache's
   reads found in it, the graphics card's busy share; a drive and an interface have none). Every row as tall, measured
   once. levels[]: each row's, 0 to 100 (-1: none), as fill_parts last filled the list. */
static int levels[4 + NETS + DISKS];

static int part_draw(struct gui_item *it)
{
    const struct gui_vrow *r = it->row;
    int level = it->index >= 0 && it->index < 4 + NETS + DISKS ? levels[it->index] : -1;
    int x = it->r.x + 4, y = it->r.y + 3;
    int h = it->r.h - 6, tx = x + 16, line = (it->r.h - 2 * it->font->height) / 3;
    struct gfx_rect m = { x, y, 10, h };
    if (level >= 0) {                           /* (the meter: its share filled from the foot, in the accent) */
        int f = (h - 2) * level / 100;
        gui_draw_field(it->s, &m, !(it->state & GUI_IS_DISABLED));
        gfx_fill(it->s, x + 1, y + 1 + (h - 2 - f), 8, f, GUI_MARK);
    }
    if (r->cell[0])
        gui_text_fit(it->s, tx, it->r.y + line, it->r.x + it->r.w - tx - 2, it->font, r->cell[0], it->fg);
    if (r->cell[1])
        gui_text_fit(it->s, tx, it->r.y + 2 * line + it->font->height, it->r.x + it->r.w - tx - 2, it->font, r->cell[1],
                     it->state & GUI_IS_CHOSEN ? it->fg : GUI_DIM);
    return 1;
}

static void part_measure(struct gui_item *it) { it->height = 2 * it->font->height + 8; }

/* The list of parts, each with its figure now; filled again only when a figure changed, the one chosen kept. */
static void fill_parts(void)
{
    char t[4 + NETS + DISKS][2][24], sig[sizeof parts_sig];
    const char *cells[2];
    int ids[4 + NETS + DISKS], lv[4 + NETS + DISKS] = { 0 }, n = 0, i, k, keep = -1;
    unsigned turns;
    unsigned found, all;
    size_t m = 0;
    snprintf(t[0][0], 24, "%s", GUI_T("Processor")), snprintf(t[0][1], 24, "%d%%", pct_now);
    snprintf(t[1][0], 24, "%s", GUI_T("Memory"));
    snprintf(t[1][1], 24, "%u%%", mem.total_kb ? (unsigned)((unsigned long long)(mem.total_kb - mem.free_kb) * 100
                                                             / mem.total_kb) : 0);
    snprintf(t[2][0], 24, "%s", GUI_T("Disk cache"));
    minute_reads(&found, &all);
    share_text(t[2][1], 24, found, all);
    lv[0] = pct_now < 0 ? 0 : pct_now > 100 ? 100 : pct_now;
    lv[1] = atoi(t[1][1]);
    lv[2] = all ? (int)((unsigned long long)found * 100 / all) : -1;
    ids[0] = P_CPU, ids[1] = P_MEM, ids[2] = P_DISK, n = 3;
    for (i = 0; i < ndsk; i++, n++) {          /* (2.38: the drives, read while the page shows) */
        k = dsk_order[i];
        snprintf(t[n][0], 24, GUI_T("Disk %c:"), (char)dsk[k].d.letter);
        if (dsk[k].have)
            mon_rate(t[n][1], 24, dsk[k].rd_rate + dsk[k].wr_rate);
        else
            snprintf(t[n][1], 24, "-");
        ids[n] = P_DRV + k;
        lv[n] = -1;
    }
    for (i = 0; i < nlisted && n < 3 + DISKS + NETS; i++, n++) {
        k = net_order[i];
        snprintf(t[n][0], 24, "%s", net[k].n.name);
        if (unplugged(&net[k]))
            snprintf(t[n][1], 24, "%s", GUI_T("no cable"));     /* ("unplugged" is cut) */
        else if (net[k].n.up)
            mon_rate(t[n][1], 24, net[k].rx_rate + net[k].tx_rate);
        else
            snprintf(t[n][1], 24, "%s", GUI_T("down"));
        ids[n] = P_NET + k;
        lv[n] = -1;
    }
    if (gpu_known) {                            /* (2.38: the card's lock, its busy share as the processor's; a
                                                   record without held_total_ms: its turns a second) */
        snprintf(t[n][0], 24, "%s", GUI_T("Graphics card"));
        lv[n] = -1;
        if (gpu_busy(&turns))                   /* (its meter the busy share, as the processor's is its use) */
            snprintf(t[n][1], 24, "%u%%", turns), lv[n] = (int)turns;
        else if (!MON_HAS(struct glos_sys_gpu, &gpu, held_total_ms) && gpu_rate(&turns))
            snprintf(t[n][1], 24, GUI_T("%u/s"), turns);
        else
            snprintf(t[n][1], 24, "-");
        ids[n++] = P_GPU;
    }
    for (i = 0; i < n; i++)
        m += (size_t)snprintf(sig + m, sizeof sig - m, "%d:%s:%s;", ids[i], t[i][0], t[i][1]);
    if (!strcmp(sig, parts_sig))
        return;
    strcpy(parts_sig, sig);
    filling = 1;
    memcpy(levels, lv, sizeof levels);
    gui_list_clear(parts);
    for (i = 0; i < n; i++) {
        cells[0] = t[i][0], cells[1] = t[i][1];
        gui_list_add(parts, cells, NULL, (void *)(size_t)ids[i]);
        if (ids[i] == shown_part)
            keep = i;
    }
    if (keep < 0) {                             /* (the interface or the drive shown has gone: the processor again) */
        keep = 0;
        show_part(P_CPU);
    }
    gui_list_set(parts, keep);
    filling = 0;
}

static void part_chosen(struct gui_widget *w, int what)
{
    int r = gui_list_get(w), p;
    if (what != GUI_ON_SELECT || filling || r < 0)
        return;
    p = (int)(size_t)gui_list_user(w, r);
    if (p == shown_part)
        return;
    show_part(p);
    printf("MONITOR part %s\n", gui_list_cell(w, r, 0));
    fflush(stdout);
}

static void span_changed(struct gui_widget *w, int what)
{
    if (what != GUI_ON_SELECT)
        return;
    hour = gui_value(w) == 1;
    show_graphs();
    printf("MONITOR span %s\n", hour ? "hour" : "minute");
    fflush(stdout);
}

/* ---- each second */

/* The hour's graphs: a point once ten seconds have passed since the last, each the average over those seconds
   (memory: as it is then). */
static void hour_point(void)
{
    unsigned dt = sys.uptime_ms - hour0.at;
    int k;
    if (hour0.have && dt < HOUR_STEP)
        return;
    if (hour0.have) {
        unsigned b = sys.busy_ms - hour0.busy, i = sys.idle_ms - hour0.idle;
        int pct = b + i ? (int)((unsigned long long)b * 100 / (b + i)) : 0, v[4];
        gui_graph_add(cpu_graph[1], &pct);
        mem_values(v);
        gui_graph_add(mem_graph[1], v);
        v[0] = per_second(mem.cache_hits - hour0.hits, dt), v[1] = per_second(mem.cache_misses - hour0.misses, dt);
        v[2] = per_second(mem.cache_writes - hour0.writes, dt);
        gui_graph_add(disk_graph[1], v);
    }
    for (k = 0; k < NETS; k++) {
        int v[2] = { 0, 0 };
        if (!net[k].used)
            continue;
        if (hour0.have && net[k].listed && net[k].h_have)
            v[0] = per_second(net[k].n.rx_bytes - net[k].h_rx, dt),
            v[1] = per_second(net[k].n.tx_bytes - net[k].h_tx, dt);
        if (hour0.have)
            gui_graph_add(net_graph[k][1], v);
        net[k].h_rx = net[k].n.rx_bytes, net[k].h_tx = net[k].n.tx_bytes, net[k].h_have = net[k].listed;
    }
    hour0.at = sys.uptime_ms, hour0.busy = sys.busy_ms, hour0.idle = sys.idle_ms;
    hour0.hits = mem.cache_hits, hour0.misses = mem.cache_misses, hour0.writes = mem.cache_writes, hour0.have = 1;
}

int perf_sample(const struct glos_sys_system *s, const struct glos_sys_memory *m, int shown)
{
    int k, first = !have_last;
    sys = *s, mem = *m;
    read_nets();
    if (have_last) {
        unsigned b = sys.busy_ms - last.busy_ms, i = sys.idle_ms - last.idle_ms, dt = sys.uptime_ms - last.uptime_ms;
        int v[4];
        pct_now = b + i ? (int)((unsigned long long)b * 100 / (b + i)) : 0;
        gui_graph_add(cpu_graph[0], &pct_now);
        mem_values(v);
        gui_graph_add(mem_graph[0], v);
        rd_hits[rd_at] = mem.cache_hits - mem_last.cache_hits;
        rd_misses[rd_at] = mem.cache_misses - mem_last.cache_misses;
        v[0] = per_second(rd_hits[rd_at], dt), v[1] = per_second(rd_misses[rd_at], dt);
        v[2] = cw_rate = per_second(mem.cache_writes - mem_last.cache_writes, dt);     /* (0: a GLOS without them) */
        rd_at = (rd_at + 1) % SAMPLES;
        if (rd_n < SAMPLES)
            rd_n++;
        gui_graph_add(disk_graph[0], v);
        for (k = 0; k < NETS; k++) {
            struct net *e = &net[k];
            if (!e->used)
                continue;
            e->rx_rate = e->tx_rate = 0;
            if (e->listed && e->was.size) {
                e->rx_rate = (unsigned)per_second(e->n.rx_bytes - e->was.rx_bytes, dt);
                e->tx_rate = (unsigned)per_second(e->n.tx_bytes - e->was.tx_bytes, dt);
            }
            v[0] = (int)e->rx_rate, v[1] = (int)e->tx_rate;
            gui_graph_add(net_graph[k][0], v);
        }
    }
    for (k = 0; k < NETS; k++)                  /* (an interface away: no counts to go on from when it is back) */
        if (net[k].used && !net[k].listed)
            net[k].n.size = 0;
    if (mem.total_kb != mem_last.total_kb) {
        gui_graph_range(mem_graph[0], 0, (int)mem.total_kb);
        gui_graph_range(mem_graph[1], 0, (int)mem.total_kb);
    }
    hour_point();
    last = sys, mem_last = mem;
    have_last = 1;
    if (shown) {
        gpu_read();                             /* (2.38: only while the page shows) */
        read_disks();
        fill_parts();
        figures();
    }
    return first ? -1 : pct_now;
}

void perf_shown(void)
{
    gpu_read();
    read_disks();
    fill_parts();
    show_part(shown_part);
}

void perf_theme(void)
{
    mem_height();
}

/* ---- the page */

/* A panel: its caption, a graph for the minute and one for the hour (series named; colours GFX_NONE: their own),
   and a form for its figures. */
static struct gui_widget *a_panel(struct gui_widget *right, const char *caption, struct gui_widget **cap,
                                  struct gui_widget *g[2], int series, const char *const *names, const unsigned *rgb,
                                  struct gui_widget **form)
{
    struct gui_widget *p = gui_vbox(right, 2, 0), *c;
    int h, i;
    gui_grow(p, 1);
    c = gui_label(p, caption);
    if (cap)
        *cap = c;
    for (h = 0; h < 2; h++) {
        g[h] = gui_graph(p, series, h ? HOUR_POINTS : SAMPLES);
        for (i = 0; i < series; i++)
            gui_graph_series(g[h], i, GUI_T(names[i]), rgb ? rgb[i] : GFX_NONE);
        gui_size(g[h], 0, 60);
        gui_grow(g[h], 1);
        gui_visible(g[h], !h);
    }
    *form = gui_form(p);
    return p;
}

void perf_page(struct gui_widget *page)
{
    static const int widths[2] = { 88, 62 };
    static const char *const cpu_n[1] = { GUI_N("Processor") };
    static const char *const mem_n[4] = { GUI_N("GLOS"), GUI_N("Apps"), GUI_N("DOS"), GUI_N("Cache") };
    static const unsigned mem_c[4] = { 0x9030B0u, 0x2060D0u, 0xC08000u, 0x20A040u };
    static const char *const disk_n[3] = { GUI_N("Found"), GUI_N("From the disk"), GUI_N("Written") };
    static const char *const drv_n[2] = { GUI_N("Read"), GUI_N("Written") };
    static const char *const drv_rows[DISK_ROWS] = { GUI_N("Drive:"), GUI_N("Its disk:"), GUI_N("Read:"),
        GUI_N("Written:"), GUI_N("Errors:") };
    static const char *const net_n[2] = { GUI_N("In"), GUI_N("Out") };
    static const char *const net_rows[NET_ROWS] = { GUI_N("Kind:"), GUI_N("Address:"), GUI_N("Link:"),
        GUI_N("Received:"), GUI_N("Sent:"), GUI_N("Card:") };
    static const char *const gpu_rows[GPU_ROWS] = { GUI_N("Busy:"), GUI_N("Held by:"), GUI_N("Waiting:"),
        GUI_N("Turns:"), GUI_N("Last held by:"), GUI_N("Watchdog:"), GUI_N("It found:"), GUI_N("Apps using it:") };
    struct gui_widget *row, *right, *form, *p;
    unsigned green = 0x20A040u;
    int i, k;
    row = gui_hbox(page, 6, 0);
    gui_label(row, GUI_T("S&how:"));
    span = gui_choice(row, 12);
    gui_choice_add(span, GUI_T("The last minute"));
    gui_choice_add(span, GUI_T("The last hour"));
    gui_set_value(span, 0);
    gui_on(span, span_changed, 0);
    row = gui_hbox(page, 8, 0);
    gui_grow(row, 1);
    parts = gui_list(row, 2, NULL, widths);
    gui_grow(parts, 0);
    gui_owner_draw(parts, 0, part_draw, part_measure, NULL);   /* (each part in two lines by its level: above) */
    gui_on(parts, part_chosen, 0);
    right = gui_vbox(row, 0, 0);
    gui_grow(right, 1);

    panel[K_CPU] = a_panel(right, GUI_T("Processor's use:"), NULL, cpu_graph, 1, cpu_n, &green, &form);
    gui_graph_range(cpu_graph[0], 0, 100);
    gui_graph_range(cpu_graph[1], 0, 100);
    cpu_val[0] = gui_label(gui_row(form, GUI_T("Use:"), NULL), "");
    cpu_val[1] = gui_label(gui_row(form, GUI_T("Processor:"), NULL), "");

    panel[K_MEM] = a_panel(right, GUI_T("Memory in use:"), NULL, mem_graph, 4, mem_n, mem_c, &form);
    mem_text = gui_label(gui_row(form, GUI_T("Memory:"), NULL), "");
    mem_view = gui_canvas(panel[K_MEM], 200, 0, mem_draw, NULL);

    panel[K_DISK] = a_panel(right, GUI_T("The disk cache's reads and writes a second:"), NULL, disk_graph, 3, disk_n,
                            NULL, &form);
    disk_val[0] = gui_label(gui_row(form, GUI_T("Cache:"), NULL), "");
    disk_val[1] = gui_label(gui_row(form, GUI_T("Found:"), NULL), "");
    disk_val[2] = gui_label(gui_row(form, GUI_T("The last minute:"), NULL), "");
    disk_val[3] = gui_label(gui_row(form, GUI_T("Writes:"), NULL), "");

    p = panel[K_NET] = gui_vbox(right, 2, 0);
    gui_grow(p, 1);
    net_cap = gui_label(p, "");
    for (k = 0; k < NETS; k++)
        for (i = 0; i < 2; i++) {
            net_graph[k][i] = gui_graph(p, 2, i ? HOUR_POINTS : SAMPLES);
            gui_graph_series(net_graph[k][i], 0, GUI_T(net_n[0]), GFX_NONE);
            gui_graph_series(net_graph[k][i], 1, GUI_T(net_n[1]), GFX_NONE);
            gui_size(net_graph[k][i], 0, 60);
            gui_grow(net_graph[k][i], 1);
            gui_visible(net_graph[k][i], 0);
        }
    form = gui_form(p);
    for (i = 0; i < NET_ROWS; i++)
        net_val[i] = gui_label(gui_row(form, GUI_T(net_rows[i]), NULL), "");

    p = panel[K_DRV] = gui_vbox(right, 2, 0);   /* (2.38: each drive's graphs, by its place) */
    gui_grow(p, 1);
    drv_cap = gui_label(p, "");
    for (k = 0; k < DISKS; k++)
        for (i = 0; i < 2; i++) {
            drv_graph[k][i] = gui_graph(p, 2, i ? HOUR_POINTS : SAMPLES);
            gui_graph_series(drv_graph[k][i], 0, GUI_T(drv_n[0]), GFX_NONE);
            gui_graph_series(drv_graph[k][i], 1, GUI_T(drv_n[1]), GFX_NONE);
            gui_size(drv_graph[k][i], 0, 60);
            gui_grow(drv_graph[k][i], 1);
            gui_visible(drv_graph[k][i], 0);
        }
    form = gui_form(p);
    for (i = 0; i < DISK_ROWS; i++)
        drv_val[i] = gui_label(gui_row(form, GUI_T(drv_rows[i]), NULL), "");

    p = panel[K_GPU] = gui_vbox(right, 2, 0);   /* (2.38: figures alone) */
    gui_grow(p, 1);
    gui_label(p, GUI_T("The graphics card's lock: whose turn it is to draw on the card"));
    form = gui_form(p);
    for (i = 0; i < GPU_ROWS; i++)
        gpu_val[i] = gui_label(gui_row(form, GUI_T(gpu_rows[i]), NULL), "");
    for (i = 1; i < PANELS; i++)
        gui_visible(panel[i], 0);
}
