/* The desktop and the removable drives (U7, API 2.35; docs/v1/usb-plan.md): the task bar's "Safely remove" icon,
 * there while a disk that comes and goes (a USB stick) is mounted, its menu listing each ("Eject USB stick (E:)",
 * Unmount for one whose device has no eject of its own) and Disk Tools; and GLOS's notices as drives come and go:
 * one ready, one safe to remove, one not put away last time (CHKDSK /F checks it), one pulled out while written.
 * The words are drvwords.c's (built for the host's test too); the icon's picture and its place are desktray.c's.
 *
 * What it reads and is told (kernel/vm/vdos.c's, ROSS's side of U7):
 *   - vdos_drive_records, vdos_open_records: SYS STAT DRIVES' and OPEN_FILES' records (kernel/include/vdos.h),
 *     read on the desktop's thread with the manager's lock let go (deskdrv_poll), twice a second and at once after
 *     news. Weak stand-ins below (no drives: no icon) until vdos.c has them.
 *   - desk_drive_event (desk.h): each GLOS_EV_DRIVE vdos.c tells the "*:" watches, from any thread, interrupts on
 *     or off: queued here, said at the next turn, and logged a line each: "GLOS-DESK drive WHAT E:" (WHAT came,
 *     safe, went, pulled, pulled-lost, unclean; "-" for no letter), what usbtest.py looks for.
 *   - vdos_disk_unmount (vm.h): the eject itself, the shell's EJECT's own call, on a kernel thread of its own (the
 *     write-out and a stick's START STOP UNIT wait there, never the desktop). Its SAFE is said once, whether
 *     vdos.c's event or this file's own says it first. */
#include <string.h>

#include "deskint.h"
#include "drvwords.h"
#include "io.h"
#include "kprintf.h"
#include "mm.h"
#include "popmenu.h"
#include "sched.h"
#include "timer.h"
#include "vm.h"

/* vdos.c's (ROSS's; kernel/include/vdos.h): weak stand-ins until it lands, the strong ones taking their place then
   (and these dropped: docs/v1/usb-plan.md, U7's desktop half). */
u32 vdos_drive_records(struct glos_sys_drive *o, u32 max) __attribute__((weak));
u32 vdos_open_records(struct glos_sys_open *o, u32 max) __attribute__((weak));
u32 vdos_drive_records(struct glos_sys_drive *o, u32 max) { (void)o, (void)max; return 0; }
u32 vdos_open_records(struct glos_sys_open *o, u32 max) { (void)o, (void)max; return 0; }

#define KNOWN 32
#define EVQ 8
#define OPENS 24

/* The drives as last read, and as they were before that (an event's drive is found in either: one pulled out is in
   the older list alone, one come in the newer). The desktop's thread's alone. */
static struct glos_sys_drive known[KNOWN], before[KNOWN], polled[KNOWN];
static u32 nknown, nbefore, last_poll;

/* News from vdos.c, for the next turn (interrupts off while it is changed). */
static struct glos_ev_drive evq[EVQ];
static u32 nev;
static volatile u8 fresh;               /* news came: the drives read again at once, its words after that */

static struct {
    volatile u8 busy;                   /* an eject under way (one at a time) */
    int letter, eject;
    u32 slot, letters;
} job;

void desk_drive_event(const struct glos_ev_drive *e)
{
    u32 f = irq_save();
    if (nev < EVQ)
        evq[nev++] = *e;
    fresh = 1;
    irq_restore(f);
    desk_kick();
}

void deskdrv_poll(void)
{
    u32 now = timer_ticks(), n;
    int news = fresh;
    if (!news && last_poll && now - last_poll < 512)
        return;
    fresh = 0;
    last_poll = now ? now : 1;
    n = vdos_drive_records(polled, KNOWN);
    if (n > KNOWN)
        n = KNOWN;
    if (n != nknown || memcmp(polled, known, n * sizeof polled[0])) {
        memcpy(before, known, nknown * sizeof known[0]);
        nbefore = nknown;
        memcpy(known, polled, n * sizeof polled[0]);
        nknown = n;
        news = 1;
    }
    if (news)
        desk_kick();                            /* (the icon, and the news's words, at the next turn) */
}

int deskdrv_tip(char *tip, u32 room)
{
    u32 i, k = 0;
    for (i = 0; i < nknown; i++)
        k += drvw_tray(&known[i]) != 0;
    tip[0] = 0;
    if (!k)
        return 0;
    drvw_tip(known, nknown, tip, room);
    return 1;
}

void deskdrv_turn(struct wm *m, int started)
{
    static u32 said_what, said_letter, said_at;
    static struct glos_sys_drive both[2 * KNOWN];   /* (the desktop's thread's alone: not on its stack) */
    struct glos_ev_drive e[EVQ];
    char title[48], text[128];
    u32 n, i, f, now = timer_ticks();
    (void)m;
    if (fresh)
        return;                                 /* (the drives are read first: deskdrv_poll, after this turn) */
    f = irq_save();
    n = nev;
    memcpy(e, evq, n * sizeof e[0]);
    nev = 0;
    irq_restore(f);
    memcpy(both, before, nbefore * sizeof both[0]);
    memcpy(both + nbefore, known, nknown * sizeof both[0]);
    for (i = 0; i < n; i++) {
        static const char *const what[] = { "?", "came", "went", "safe", "unclean", "pulled" };
        char l[3] = { '-', 0, 0 };
        if (e[i].what == said_what && e[i].letter == said_letter && now - said_at < 2048)
            continue;                           /* (said already: vdos.c's SAFE and this file's own) */
        if (e[i].what == GLOS_DRV_CAME && !started)
            continue;                           /* (a stick there when the desktop started is no news) */
        said_what = e[i].what, said_letter = e[i].letter, said_at = now;
        if (e[i].letter >= 'A' && e[i].letter <= 'Z')
            l[0] = (char)e[i].letter, l[1] = ':';
        kprintf("GLOS-DESK drive %s%s %s\n", e[i].what <= GLOS_DRV_PULLED ? what[e[i].what] : "?",
                e[i].what == GLOS_DRV_PULLED && e[i].lost ? "-lost" : "", l);     /* (one a piece of news the desktop
                                                   took: QEMU's usbtest.py checks the desktop's end by them) */
        if (drvw_notice(&e[i], both, nbefore + nknown, title, sizeof title, text, sizeof text))
            deskshell_note(title, text);
    }
}

/* ---- the icon's menu, and the eject's own thread */

enum { GO_DISKS = 0x10000 };

static void eject_thread(void *arg)
{
    struct glos_sys_open *o = kmalloc(OPENS * sizeof *o);
    char msg[160], title[48], text[128];
    u32 n = 0;
    int r;
    (void)arg;
    r = vdos_disk_unmount(job.letter - 'A', job.eject, msg, sizeof msg);
    kprintf("GLOS-DESK %s %c: %s\n", job.eject ? "eject" : "unmount", (char)job.letter, r ? "refused" : "done");
    if (r == 0) {                               /* (its notice: once, whoever says it first) */
        struct glos_ev_drive e;
        memset(&e, 0, sizeof e);
        e.what = GLOS_DRV_SAFE, e.letter = (unsigned)job.letter, e.slot = job.slot, e.letters = job.letters;
        desk_drive_event(&e);
    } else {
        if (o)
            n = vdos_open_records(o, OPENS);
        drvw_busy(job.letter, job.letters, o, n > OPENS ? OPENS : n, msg, title, sizeof title, text, sizeof text);
        desk_notify_own(title, text);
    }
    if (o)
        kfree(o);
    job.busy = 0;
    fresh = 1;
    desk_kick();
    thread_exit();
}

static void chosen(struct wm *m, u32 data)
{
    u32 i;
    (void)m;
    if (data == GO_DISKS) {
        api2_shell_start("DISKS.EXE", NULL);
        return;
    }
    if (job.busy || !data)
        return;
    job.letter = (int)(data & 0xFF), job.eject = (data >> 8) & 1;
    job.slot = 0, job.letters = 1u << (job.letter - 'A');
    for (i = 0; i < nknown; i++)                /* (the drive's disk, and its other volumes: put away whole) */
        if (known[i].letter == (u32)job.letter)
            job.slot = known[i].slot;
    for (i = 0; job.slot && i < nknown; i++)
        if (known[i].slot == job.slot && known[i].letter >= 'A' && known[i].letter <= 'Z')
            job.letters |= 1u << (known[i].letter - 'A');
    job.busy = 1;
    if (!thread_create_sized("eject", PRIO_NORMAL, eject_thread, 0, SHELL_STACK)) {   /* (the write-out's depth, as
                                                   a shell thread's EJECT has it) */
        job.busy = 0;
        deskshell_note("Safely remove", "There is no memory for that now.");
    }
}

void deskdrv_press(struct wm *m, int what, const struct gfx_rect *r, s32 edge, int below)
{
    struct popmenu *pm;
    char t[PM_TEXT];
    u32 i;
    if (what == 2) {                            /* twice: Disk Tools, its Mount and Unmount */
        chosen(m, GO_DISKS);
        return;
    }
    pm = deskpop_begin(m);
    if (job.busy) {
        ksnprintf(t, sizeof t, "Putting %c: away...", (char)job.letter);
        pm_add(pm, t, PMI_TEXT, 0);
    }
    for (i = 0; i < nknown; i++)
        if (drvw_tray(&known[i])) {
            drvw_item(&known[i], t, sizeof t);
            pm_add(pm, t, job.busy ? PMI_OFF : 0, known[i].letter | (known[i].flags & GLOS_DRVS_EJECTABLE ? 0x100u : 0));
        }
    pm_add(pm, "", PMI_SEP, 0);
    pm_add(pm, "&Disk Tools...", 0, GO_DISKS);
    deskpop_show(m, r->x, edge, !below, chosen);
}
