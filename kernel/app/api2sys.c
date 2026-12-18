/* API 2.0's SYS (include/glos/api.h; docs/v1/phase-b.md step 9): what GLOS knows of the system, for System
 * Monitor and Task Manager: STAT (figures, a kind at a time: structures, or the lines GLOS's own commands
 * print), PROGRAMS (apps and jobs, with who started each), LOG (GLOS's log from a place on, and an event when
 * it has more), KILL. */
#include <string.h>

#include "cpurate.h"
#include "services.h"
#include "agent.h"
#include "agent.h"
#include "shsess.h"
#include "api2int.h"
#include "cache.h"
#include "desk.h"
#include "display.h"
#include "dpmi.h"
#include "ndm.h"
#include "glos/bootinfo.h"
#include "gpu.h"
#include "io.h"
#include "kprintf.h"
#include "lpt.h"
#include "mixer.h"
#include "mm.h"
#include "nic.h"
#include "pci.h"
#include "sched.h"
#include "session.h"
#include "stat.h"
#include "timer.h"
#include "usb.h"
#include "devlist.h"
#include "vm.h"
#include "vdos.h"

#define TEXT_ROOM 4096u
#define DEV_ROOM 12288u                 /* (the devices' list: a PC's thirty and their details) */
#define DEVLIST_ROOM (128u * sizeof(struct glos_sys_device))   /* (2.41: DEVICE_LIST's records grew to 220 bytes) */
#define OPEN_ROOM 16384u                /* (2.35: OPEN_FILES, up to 96 handles of 164 bytes) */
#define THREAD_ROOM (128u * sizeof(struct glos_sys_thread))   /* (2.38: THREAD_LIST, 128 threads) */
#define USB_ROOM (24u * sizeof(struct glos_sys_usb))  /* (2.36: USB_LIST, uhci.c's 8 controllers and 16 devices at
                                                   most: every record fits, so the count is always the whole) */

static void put_str(char *to, u32 room, const char *from)
{
    u32 i;
    for (i = 0; from[i] && i < room - 1; i++)
        to[i] = from[i];
    to[i] = 0;
}

/* The structures or the text in buf (len bytes; each structure `each` bytes, 0 for text), as far as the app has
   room: whole structures only. */
static int give(struct trapframe *tf, struct glos_sys_stat *q, u32 size, const void *buf, u32 len, u32 each)
{
    u32 n = len <= q->room ? len : q->room;
    if (each)
        n -= n % each;
    q->length = len;
    q->count = each ? n / each : 0;
    if ((n && user_wr((u16)tf->ds, q->buffer, buf, n) != 0) || a2_wr(tf, q, sizeof *q, size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    return n < len ? a2_fail(tf, GLOS_E_ROOM) : a2_ok(tf, 0);
}

int api2_sys_stat(struct trapframe *tf)         /* (for any program: api2.c) */
{
    struct glos_sys_stat q;
    u32 size, n = 0, vram = 0, x;
    char *b;
    int r, i;
    if (a2_rd(tf, &q, sizeof q, &size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (!(b = kmalloc(q.kind == GLOS_STAT_OPEN_FILES ? OPEN_ROOM : q.kind == GLOS_STAT_USB_LIST ? USB_ROOM
                      : q.kind == GLOS_STAT_THREAD_LIST ? THREAD_ROOM
                      : q.kind == GLOS_STAT_DEVICE_LIST ? DEVLIST_ROOM
                      : q.kind == GLOS_STAT_DEVICES ? DEV_ROOM : TEXT_ROOM)))
        return a2_fail(tf, GLOS_E_MEMORY);
    switch (q.kind) {
    case GLOS_STAT_SYSTEM: {
        struct glos_sys_system *s = (struct glos_sys_system *)b;
        u32 now = timer_ticks();
        memset(s, 0, sizeof *s);
        s->size = sizeof *s;
        s->uptime_ms = a2_ms_of(now);
        s->idle_ms = a2_ms_of(sched_idle_ticks());
        s->busy_ms = s->uptime_ms > s->idle_ms ? s->uptime_ms - s->idle_ms : 0;
        s->cpu_family = vm.bi->cpu_family;
        s->threads = sched_threads();
        s->apps = app_count();
        s->windows = desk_windows(0, 0, 0);
        net_counts(s->ip, &s->net_rx, &s->net_tx, s->nic, sizeof s->nic);
        display_counts(&s->screen_w, &s->screen_h, &s->screen_bpp, &s->accel, &vram);
        mixer_counts(&s->mixer_rate, &s->streams, &s->underruns);
        s->agent = (vm.bi->flags & BI_F_AGENT) != 0;
        put_str(s->hostname, sizeof s->hostname, vm.bi->hostname[0] ? vm.bi->hostname : "glos");
        vm_glos_home(s->home, sizeof s->home);
        s->boot[0] = vm_boot_drive(), s->boot[1] = ':', s->boot[2] = '\\', s->boot[3] = 0;
        put_str(s->card, sizeof s->card, s->accel ? "Matrox" : s->screen_w ? "VESA" : "");
        if (session_active())
            put_str(s->session, sizeof s->session, session_prog());
        {                                       /* (2.21: the CPU, and its rating: kernel/core/cpurate.c) */
            struct cpu_rating c;
            cpurate_get(&c);
            s->cpu_signature = c.signature, s->cpu_mhz = c.mhz;
            s->cpu_rating = c.rating, s->cpu_rating_time = c.time;
            s->machine = dctx && dctx->machine ? ndm_id(dctx->machine) : 0;   /* (2.22, N6g.6a) */
            put_str(s->cpu_rating_ref, sizeof s->cpu_rating_ref, c.ref);
            put_str(s->cpu_name, sizeof s->cpu_name, c.name);
        }
        r = give(tf, &q, size, b, sizeof *s, sizeof *s);
        break;
    }
    case GLOS_STAT_MEMORY: {
        struct glos_sys_memory *m = (struct glos_sys_memory *)b;
        memset(m, 0, sizeof *m);
        m->size = sizeof *m;
        m->total_kb = pmm_total_frames() * 4;
        m->free_kb = mm_avail_frames() * 4;
        m->kernel_kb = kernel_bytes() / 1024;
        m->heap_kb = kheap_bytes() / 1024;
        m->heap_max_kb = HEAP_MAX / 1024;
        m->cache_kb = cache_kb();
        display_counts(&x, &x, &x, &x, &m->vram_kb);
        {                                       /* (2.33) whose the rest is; the cache's reads */
            u32 vm_kb, xms_kb, ems_total, ems_free;
            m->apps_kb = app_memory_kb(&vm_kb);
            desk_windows(0, 0, &x);
            m->apps_kb += x;
            xms_figures(&xms_kb, &x);
            ems_vm_figures(&ems_total, &ems_free);
            m->dos_kb = vm_kb + xms_kb + (ems_total - ems_free) * 16 + ndm_held_kb();
            cache_counts(&m->cache_hits, &m->cache_misses);
            m->cache_writes = cache_writes();
        }
        r = give(tf, &q, size, b, sizeof *m, sizeof *m);
        break;
    }
    case GLOS_STAT_PCI: {
        struct glos_sys_pci *p = (struct glos_sys_pci *)b;
        const struct pci_dev *d;
        for (i = 0; (d = pci_at(i)) != 0 && (u32)(i + 1) * sizeof *p <= TEXT_ROOM; i++, p++) {
            memset(p, 0, sizeof *p);
            p->size = sizeof *p;
            p->bus = d->bus, p->dev = d->dev, p->fn = d->fn, p->irq = d->irq;
            p->vendor = d->vendor, p->device = d->device;
            p->class_code = d->class, p->subclass = d->subclass, p->progif = d->progif;
            p->keeper = d->keeper;              /* (GLOS_KEEPER_ are pci.h's DEV_) */
        }
        r = give(tf, &q, size, b, (u32)i * sizeof *p, sizeof *p);
        break;
    }
    case GLOS_STAT_PRINTERS: {                  /* (2.25: kernel/drv/lpt.c's ports, as the BIOS found them) */
        struct glos_sys_printer *p = (struct glos_sys_printer *)b;
        u32 k;
        for (k = 1, i = 0; k <= 3; k++) {
            const char *who = lpt_holder(k);
            u32 st;
            if (!lpt_base(k))
                continue;
            st = strcmp(who, "plip") ? lpt_status(k) : 0;  /* (PLIP's: its lines are the link's nibbles, no
                                                   printer's state: none read, GLOS's review) */
            memset(p, 0, sizeof *p);
            p->size = sizeof *p;
            p->port = k, p->io = lpt_base(k), p->status = st;
            p->printing = !strcmp(who, "printing");
            put_str(p->holder, sizeof p->holder, who);
            p->state = who[0] && !p->printing ? GLOS_PRINTER_HELD : st & 0x20 ? GLOS_PRINTER_PAPER
                       : !(st & 0x10) ? GLOS_PRINTER_OFFLINE : st & 0x08 ? GLOS_PRINTER_FAULT
                       : !(st & 0x80) ? GLOS_PRINTER_BUSY : GLOS_PRINTER_READY;
            p++, i++;
        }
        r = give(tf, &q, size, b, (u32)i * sizeof *p, sizeof *p);
        break;
    }
    case GLOS_STAT_SERVICE_LIST:                /* (2.33: kernel/core/services.c's table) */
        n = services_list((struct glos_sys_service *)b, TEXT_ROOM / sizeof(struct glos_sys_service));
        r = give(tf, &q, size, b, n * sizeof(struct glos_sys_service), sizeof(struct glos_sys_service));
        break;
    case GLOS_STAT_NETIFS: {                    /* (2.33: the card, then the cable link, as NET STATE has them) */
        struct glos_sys_netif *o = (struct glos_sys_netif *)b;
        struct net_if k;
        u32 kind = 0;
        for (i = 0; i < 2; i++) {
            if ((i == 0 ? net_if_info(&k) : slip_if_info(&k, &kind)) != 0)
                continue;
            memset(o, 0, sizeof *o);
            o->size = sizeof *o;
            put_str(o->name, sizeof o->name, i ? "cable" : k.card);
            o->kind = i ? GLOS_NETIF_CABLE : strncmp(k.card, "usb", 3) ? GLOS_NETIF_CARD : GLOS_NETIF_USB;
            if (!i)
                memcpy(o->mac, k.mac, 6);
            o->ip = k.ip, o->mask = k.mask, o->gateway = k.gw, o->dns = k.dns[0];
            o->up = k.up;
            o->rx_frames = k.rx, o->tx_frames = k.tx, o->rx_bytes = k.rx_bytes, o->tx_bytes = k.tx_bytes;
            o->rx_errors = k.rx_errors, o->tx_errors = k.tx_errors, o->drops = k.drops;
            o->io = k.io, o->irq = k.irq, o->speed = k.speed, o->duplex = k.duplex;
            o->link = i ? (k.up ? GLOS_LINK_UP : GLOS_LINK_DOWN) : k.link;    /* (2.38) */
            o++;
        }
        r = give(tf, &q, size, b, (u32)((char *)o - b), sizeof *o);
        break;
    }
    case GLOS_STAT_DEVICE_LIST:                 /* (2.33: kernel/drv/devlist.c's lines, as records) */
        n = dev_records((struct glos_sys_device *)b, DEVLIST_ROOM / sizeof(struct glos_sys_device));
        r = give(tf, &q, size, b, n * sizeof(struct glos_sys_device), sizeof(struct glos_sys_device));
        break;
    case GLOS_STAT_DRIVES:                      /* (2.35, U7: kernel/vm/vdos.c's drives, as records) */
        n = vdos_drive_records((struct glos_sys_drive *)b, TEXT_ROOM / sizeof(struct glos_sys_drive));
        r = give(tf, &q, size, b, n * sizeof(struct glos_sys_drive), sizeof(struct glos_sys_drive));
        break;
    case GLOS_STAT_OPEN_FILES:                  /* (2.35, U7: vdos.c's register of open handles) */
        n = vdos_open_records((struct glos_sys_open *)b, OPEN_ROOM / sizeof(struct glos_sys_open));
        r = give(tf, &q, size, b, n * sizeof(struct glos_sys_open), sizeof(struct glos_sys_open));
        break;
    case GLOS_STAT_USB_LIST:                    /* (2.36: kernel/drv/uhci.c's controllers and devices, as records) */
        n = usb_records((struct glos_sys_usb *)b, USB_ROOM / sizeof(struct glos_sys_usb));
        if (n > USB_ROOM / sizeof(struct glos_sys_usb))
            n = USB_ROOM / sizeof(struct glos_sys_usb);      /* (never: MAX_HC + MAX_DEV) */
        r = give(tf, &q, size, b, n * sizeof(struct glos_sys_usb), sizeof(struct glos_sys_usb));
        break;
    case GLOS_STAT_THREAD_LIST:                 /* (2.38: sched.c's threads, as records) */
        n = sched_thread_records((struct glos_sys_thread *)b, THREAD_ROOM / sizeof(struct glos_sys_thread));
        if (n > THREAD_ROOM / sizeof(struct glos_sys_thread))
            n = THREAD_ROOM / sizeof(struct glos_sys_thread);   /* (the rest unsaid: GLOS_E_ROOM can't say more
                                                   than fits; 128 threads) */
        r = give(tf, &q, size, b, n * sizeof(struct glos_sys_thread), sizeof(struct glos_sys_thread));
        break;
    case GLOS_STAT_STREAM_LIST:                 /* (2.38: mixer.c's streams) */
        n = mixer_stream_records((struct glos_sys_stream *)b, TEXT_ROOM / sizeof(struct glos_sys_stream));
        r = give(tf, &q, size, b, n * sizeof(struct glos_sys_stream), sizeof(struct glos_sys_stream));
        break;
    case GLOS_STAT_GPU:                         /* (2.38: gpu.c's lock) */
        gpu_record((struct glos_sys_gpu *)b);
        r = give(tf, &q, size, b, sizeof(struct glos_sys_gpu), sizeof(struct glos_sys_gpu));
        break;
    case GLOS_STAT_LOG_KINDS: {                 /* (2.41: kprintf.c's counts, kept as the lines went into the log) */
        struct glos_sys_log_kind *o = (struct glos_sys_log_kind *)b;
        u32 lines, warnings, last;
        char name[16];
        n = 0;
        while ((n + 1) * sizeof *o <= TEXT_ROOM && klog_kind(n, name, &lines, &warnings, &last)) {
            memset(&o[n], 0, sizeof o[n]);
            o[n].size = sizeof o[n];
            memcpy(o[n].prefix, name, sizeof o[n].prefix);
            o[n].prefix[sizeof o[n].prefix - 1] = 0;
            o[n].lines = lines, o[n].warnings = warnings, o[n].last_ms = (u32)(((u64)last * 1000u) >> 10);
            n++;
        }
        r = give(tf, &q, size, b, n * sizeof *o, sizeof *o);
        break;
    }
    case GLOS_STAT_NET:
        n = net_stat(b, TEXT_ROOM, 0);
        r = give(tf, &q, size, b, n, 0);
        break;
    case GLOS_STAT_AUDIO:
        n = mixer_stat(b, TEXT_ROOM);
        r = give(tf, &q, size, b, n, 0);
        break;
    case GLOS_STAT_USB:
        n = (u32)usb_stat(b, TEXT_ROOM);
        r = give(tf, &q, size, b, n, 0);
        break;
    case GLOS_STAT_DISPLAY:
        n = display_stat(b, TEXT_ROOM);
        n += gpu_stat(b + n, TEXT_ROOM - n);
        r = give(tf, &q, size, b, n, 0);
        break;
    case GLOS_STAT_CACHE:
        n = cache_stat(b, TEXT_ROOM);
        r = give(tf, &q, size, b, n, 0);
        break;
    case GLOS_STAT_THREADS:
        n = sched_stat(b, TEXT_ROOM);
        r = give(tf, &q, size, b, n, 0);
        break;
    case GLOS_STAT_SERVICES:
        n = services_stat(b, TEXT_ROOM);
        r = give(tf, &q, size, b, n, 0);
        break;
    case GLOS_STAT_DEVICES:
        n = dev_list(b, DEV_ROOM);
        r = give(tf, &q, size, b, n, 0);
        break;
    default:
        r = a2_fail(tf, GLOS_E_ARGUMENT);
    }
    kfree(b);
    return r;
}

static int programs(struct trapframe *tf)
{
    struct glos_sys_stat q;
    struct kprog *old;                  /* (the records the kernel's lists give: stat.c) */
    struct glos_program *p;
    u32 size, n, i, k;
    char *b;
    int r;
    if (a2_rd(tf, &q, sizeof q, &size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (!(b = kmalloc(2 * TEXT_ROOM)))
        return a2_fail(tf, GLOS_E_MEMORY);
    old = (struct kprog *)(b + TEXT_ROOM);
    n = stat_apps(old, TEXT_ROOM) / sizeof *old;
    p = (struct glos_program *)b;
    for (i = k = 0; i < n && (k + 1) * sizeof *p <= TEXT_ROOM; i++) {
        if (old[i].kind > 1)
            continue;
        memset(p, 0, sizeof *p);
        p->size = sizeof *p;
        p->kind = old[i].kind;
        p->id = old[i].id;
        p->state = old[i].state;
        p->busy_ms = old[i].busy_ms;
        p->mem_kb = old[i].mem_kb;
        p->windows = old[i].windows;
        memcpy(p->name, old[i].name, sizeof p->name);
        p->answering = !old[i].hung;            /* (2.33; a job: 1, 0 threads, the system VM's) */
        p->threads = old[i].threads, p->machine = old[i].machine;
        if (p->kind == GLOS_PROG_APP) {
            p->job = app_began_as(p->id);
            p->by = p->job ? agent_job_by(p->job) : 0;
        } else {
            p->by = agent_job_by(p->id);
        }
        p++, k++;
    }
    r = give(tf, &q, size, b, k * sizeof *p, sizeof *p);
    kfree(b);
    return r;
}

static int kill_call(struct app *a, struct trapframe *tf)
{
    struct glos_sys_kill q;
    u32 size;
    if (a2_rd(tf, &q, sizeof q, &size) != 0 || q.what > GLOS_KILL_ASK)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (q.what == GLOS_KILL_ASK)                /* (anybody may ask) */
        return app_ask_end(q.id) == 0 ? a2_ok(tf, 0) : a2_fail(tf, GLOS_E_NOT_FOUND);
    if (!app_own(a))
        return a2_fail(tf, GLOS_E_REFUSED);     /* (ending others' programs is for GLOS's own: Task Manager) */
    if (q.what == GLOS_KILL_APP) {
        if (!app_alive(q.id))
            return a2_fail(tf, GLOS_E_NOT_FOUND);
        app_kill_id(q.id, "sys");
        return a2_ok(tf, 0);
    }
    if ((q.what == GLOS_KILL_JOB ? agent_kill_seq(q.id) : agent_kill()) != 0)
        return a2_fail(tf, GLOS_E_NOT_FOUND);
    return a2_ok(tf, 0);
}

/* LOG: for any program (GLOSLOG's: a program a batch file started can't be an app); following it is an app's. */
int api2_sys_log(struct app *a, struct trapframe *tf)
{
    struct glos_sys_log q;
    u32 size, pos, n, want;
    char *b;
    if (a2_rd(tf, &q, sizeof q, &size) != 0 || q.follow > 1)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (q.follow && !a)
        return a2_fail(tf, GLOS_E_NOT_APP);
    want = q.room < TEXT_ROOM ? q.room : TEXT_ROOM;
    if (!(b = kmalloc(TEXT_ROOM)))
        return a2_fail(tf, GLOS_E_MEMORY);
    pos = q.pos;
    if (klog_pos() - pos > 0x80000000u)         /* (a place that is not one of the log's: its end) */
        pos = klog_pos();
    n = klog_from(&pos, b, want);               /* (a place the log has gone past: from the oldest kept) */
    q.prefixes[sizeof q.prefixes - 1] = 0;
    if (q.prefixes[0]) {                        /* (2.41) the lines wanted alone; a last line cut short given again
                                                   whole next time (its start the next place) */
        u32 i = 0, o = 0, l;
        while (i < n) {
            for (l = i; l < n && b[l] != '\n'; l++)
                ;
            if (l == n) {                       /* (unended: cut at the room, or still being written) */
                pos -= n - i;
                break;
            }
            if (klog_wanted(b + i, l - i + (l < n), q.prefixes)) {
                memmove(b + o, b + i, l - i + (l < n));
                o += l - i + (l < n);
            }
            i = l + 1;
        }
        n = o;
    }
    q.length = n;
    q.next = pos;
    if (a) {
        a->v2->log_follow = (u8)q.follow;
        a->v2->log_told = pos;                  /* (the event is for what comes after this) */
        memcpy(a->v2->log_prefixes, q.prefixes, sizeof a->v2->log_prefixes);
    }
    if ((n && user_wr((u16)tf->ds, q.buffer, b, n) != 0) || a2_wr(tf, &q, sizeof q, size) != 0) {
        kfree(b);
        return a2_fail(tf, GLOS_E_ARGUMENT);
    }
    kfree(b);
    return a2_ok(tf, 0);
}

/* Each tick, for an app that follows the log: told once when it has more than the app last read. */
void api2_sys_tick(struct app *a)
{
    struct api2 *s = a->v2;
    struct glos_ev ev;
    if (!s->log_follow || klog_pos() == s->log_told)
        return;
    if (s->log_prefixes[0] && !klog_has_line(s->log_told, s->log_prefixes)) {
        s->log_told = klog_pos();               /* (2.41: nothing it wants came: not woken for it) */
        return;
    }
    memset(&ev, 0, sizeof ev);
    ev.size = sizeof ev;
    ev.kind = GLOS_EV_LOG;
    if (a2_post(a, &ev, 1) == 0)
        s->log_told = klog_pos();               /* (not again until LOG has been called and more has come) */
}

/* GLOS asks an app to end (glos exit; KILL's ASK): GLOS_EV_END. */
void api2_end_event(struct app *a)
{
    struct glos_ev ev;
    if (!a->v2)
        return;
    memset(&ev, 0, sizeof ev);
    ev.size = sizeof ev;
    ev.kind = GLOS_EV_END;
    a2_post(a, &ev, 1);
}

/* TERMINAL (2.1): the terminal of a program run at one (GLOS_INIT_TERMINAL), which is the shell's session that
   started it (kernel/shell/shsess.c). Refused for a program that has none. */
static int terminal(struct app *a, struct trapframe *tf)
{
    struct glos_sys_terminal q;
    struct shsess *s;
    u8 buf[512];
    u32 size, f, done = 0, n, cols = 0, rows = 0;
    int ok;
    if (!a)
        return a2_fail(tf, GLOS_E_NOT_APP);
    if (a2_rd(tf, &q, sizeof q, &size) != 0 || q.what > GLOS_TERMINAL_WRITE)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    do {
        n = q.what == GLOS_TERMINAL_INFO ? 0 : q.length - done < sizeof buf ? q.length - done : sizeof buf;
        if (q.what == GLOS_TERMINAL_WRITE && n && user_rd((u16)tf->ds, q.buffer + done, buf, n) != 0)
            return a2_fail(tf, GLOS_E_ARGUMENT);
        f = irq_save();                         /* (the session is there while the agent's job says so; #84: a
                                                   machine's app, the session that started its machine, while it
                                                   says so: shsess clears it before letting go of the machine) */
        if (a->machine) {
            s = app_terminal(a) ? ndm_term(a->machine) : 0;
            ok = s && shsess_term_is(s, ndm_job_seq(a->machine), &cols, &rows);
        } else {
            s = app_terminal(a) && app_job_of(a) ? agent_job_session(app_job_of(a)) : 0;
            ok = s && shsess_term_is(s, agent_job_seq(app_job_of(a)), &cols, &rows);
        }
        if (ok && q.what == GLOS_TERMINAL_READ)
            n = shsess_term_read(s, buf, n);
        else if (ok && q.what == GLOS_TERMINAL_WRITE)
            n = shsess_term_write(s, buf, n);
        irq_restore(f);
        if (!ok)
            return a2_fail(tf, GLOS_E_REFUSED);
        if (q.what == GLOS_TERMINAL_READ && n && user_wr((u16)tf->ds, q.buffer + done, buf, n) != 0)
            return a2_fail(tf, GLOS_E_ARGUMENT);
        done += n;
    } while (n == sizeof buf && done < q.length);
    q.done = done;
    q.cols = cols, q.rows = rows;
    return a2_wr(tf, &q, sizeof q, size) != 0 ? a2_fail(tf, GLOS_E_ARGUMENT) : a2_ok(tf, 0);
}

int api2_sys(struct app *a, struct trapframe *tf, u32 n)
{
    switch (GLOS_FN(GLOS_AREA_SYS, n)) {
    case GLOS_SYS_STAT:                         /* (answered before this, in api2_call) */
        return api2_sys_stat(tf);
    case GLOS_SYS_KILL:
        return kill_call(a, tf);
    case GLOS_SYS_LOG:
        return api2_sys_log(a, tf);
    case GLOS_SYS_PROGRAMS:
        return programs(tf);
    case GLOS_SYS_TERMINAL:
        return terminal(a, tf);
    }
    return a2_fail(tf, GLOS_E_FUNCTION);
}
