/* kmain: the M1 kernel, grown since. Takes over the CPU tables and memory,
 * runs the kernel clock for about a second against PIT channel 2, reports,
 * and at GLOS's end restores the PIC and RTC as the loader (GLOSLDR.SYS)
 * found them and returns to its resident stub (supervisor.md §2,
 * milestones-m0-m4.md M1). */
#include "glos/bootinfo.h"
#include "arch.h"
#include "cache.h"
#include "clock.h"
#include "cpurate.h"
#include "hwmon.h"
#include "power.h"
#include "desk.h"
#include "display.h"
#include "gdb.h"
#include "io.h"
#include "kcfg.h"
#include "services.h"
#include "lcon.h"
#include "kmod.h"
#include "kprintf.h"
#include "midi.h"
#include "mixer.h"
#include "mm.h"
#include "nic.h"
#include "pci.h"
#include "random.h"
#include "sched.h"
#include "scon.h"
#include "sshd.h"
#include "starts.h"
#include "timer.h"
#include "vm.h"
#include "../drv/pcicard.h"

#define WINDOWS 18                              /* 18 x 54.925 ms = 988.6 ms */

void cpu_set_df_cr3(u32 cr3);

/* /SELFTEST: a bulk thread that never blocks and an urgent one that sleeps
   10 ticks at a time, beside the VM. The report at leave shows the budget
   and the sleeper's lateness (tests/loopa/jobs.py sched). */
static volatile u32 burn_count, sleeper_wakes, sleeper_late_max;

static void burn(void *arg)
{
    (void)arg;
    for (;;)
        burn_count++;
}

static void sleeper(void *arg)
{
    u32 want = timer_ticks(), late;
    (void)arg;
    for (;;) {
        want += 10;
        thread_sleep_until(want);
        late = timer_ticks() - want;
        if (late > sleeper_late_max)
            sleeper_late_max = late;
        sleeper_wakes++;
    }
}

void selftest_report(void)
{
    kprintf("GLOS-SCHEDTEST wakes=%u late_max=%u burn=%u\n", sleeper_wakes, sleeper_late_max, burn_count);
}

u32 crypto_selftest(char *line, u32 room);     /* (kat.c) */

static void kat_thread(void *arg)
{
    (void)arg;
    crypto_selftest(0, 0);
}

static void selftest_start(void)
{
    thread_create("kat", PRIO_BULK, kat_thread, NULL);
    thread_create("burn", PRIO_BULK, burn, NULL);
    thread_create("sleeper", PRIO_URGENT, sleeper, NULL);
}

/* The kernel's own copy: the loader's data is GLOS's own DOS's once its
   resident stub is all that is left of it (supervisor.md §2.2). */
static struct bootinfo kbi;

void kmain(struct bootinfo *loader_bi)
{
    struct bootinfo *bi = &kbi;
    u32 t0, t1, expect, mhz = 0, rescue;
    u64 c0 = 0, c1 = 0;
    void *probe;
    int i, tsc;

    serial_init(COM1);
    if (loader_bi->magic != BOOTINFO_MAGIC || loader_bi->version != BOOTINFO_VERSION
        || loader_bi->size != sizeof kbi)
        leave_to_loader(3, loader_bi->pd_phys);
    kbi = *loader_bi;
    tsc = (bi->cpuid_edx & 0x10) != 0;
    kprintf("GLOS-RING0 step=entry kernel=%p ranges=%u flags=%x\n", bi->kernel_phys, bi->n_ranges, bi->flags);
    cpu_init(bi->cs_base, bi->ds_base, bi->ret_off);
    cpu_features(bi->cpuid_edx);
    mtrr_init(bi->cpuid_edx);
    mm_init(bi);
    cpu_set_df_cr3(mm_cr3());
    probe = kmalloc(1000);
    kprintf("GLOS-RING0 step=mm free_kb=%u cr4=%s bits=%x heap=%p\n", pmm_free_frames() * 4,
            cpu_has_cr4 ? "yes" : "absent", cpu_cr4_bits, (u32)probe);
    kfree(probe);

    kprintf("GLOS-NATIVE step=kernel disks=%u boot_drive=%u cfg=%s\n", bi->n_disks, bi->boot_drive,
            bi->cfg_path);                      /* (GLOSLDR.SYS started it: no DOS under it; docs/v1/native-dos.md) */

    if (bi->flags & BI_F_GDB) {
        gdb_init(COM2);
        kprintf("GLOS-GDB waiting on COM2\n");
        gdb_breakpoint();
    }

    if (bi->flags & BI_F_VM) {                  /* DOS carries on in V86 mode, as a thread */
        sched_init();
        random_init(bi);
        pcicard_place(bi);                      /* ([display] card: its ranges placed before any driver looks) */
        display_init(bi);
        vm_start(bi);
        clock_init();                           /* the RTC's time, until GLOS.CFG's zone and SNTP (M10) */
        mixer_init(bi);                         /* (it plays once the desktop is up: display.c) */
        midi_init(bi);                          /* the FM chip and an MPU-401, for API 2.0's MIDI ports */
        desk_init();
        kmod_init(bi);                          /* the loadable drivers' pack, from the kernel's own file, by a
                                                   thread of its own once the threads run (kmod.c) */
        kcfg_init(bi);                          /* GLOS.CFG, read and kept by the kernel (M9) */
        services_init(bi);                      /* the background apps ([services] run; kernel/core/services.c) */
        schedule_init(bi);                      /* the commands GLOS runs at times (GLOS.DAT; kernel/core/schedule.c) */
        pci_scan();
        if (bi->flags & BI_F_SHAREIRQ)
            pci_share_test();
        display_pci_ready();                    /* (a Radeon's dead-card word from before: cleared) */
        cache_init(bi);                         /* the disk cache: its drives, the IDE ports it watches */
        lcon_init();                            /* the prompt on the PC's own screen (kernel/shell/lcon.c) */
        starts_start();                         /* (the native rescue's start count: starts.c) */
        cpurate_start();                        /* (the CPU's rating: DOS-GL's CPURATE at the first start; cpurate.c) */
        hwmon_start();                          /* (the CPU's and the board's temperature sensors: hwmon.c) */
        power_survey();                         /* (the CPU's idle states and ACPI's tables, read-only: power.c) */
        sshd_start(bi);                         /* (with no network too: GLOS's own commands are run on its
                                                   thread for every shell session; before the net thread, which
                                                   listens for it) */
        rescue = (bi->flags & BI_F_SAFE) ? scon_rescue(bi) : 0;    /* (a safe start's way back in: the serial
                                                   console, and the cable link if none is set: scon.c) */
        if (nic_probe() == 0 || bi->cable_role || (bi->flags & BI_F_USBCARD))  /* (a cable link needs no card:
                                                   docs/cable.md; a USB adapter's comes later, U10) */
            net_start(bi->flags & BI_F_SELFTEST);
        if (!nic0 && !(bi->flags & (BI_F_NOCARD | BI_F_USBCARD)))
            kmod_net_later(bi->flags & BI_F_SELFTEST);  /* (the loadable ones, once kmod's thread has the pack: a
                                                   card of theirs starts the network, or joins the cable's) */
        if (rescue)
            scon_start(rescue);
        if (bi->flags & BI_F_SELFTEST)
            selftest_start();
        kprintf_defer();                        /* (log lines are written where interrupts may come: kprintf.c) */
        sched_idle();
    }

    /* The clock: all IRQs masked but the cascade and the RTC. */
    pic_init(IRQ_BASE_MASTER, IRQ_BASE_SLAVE, 0xFEFB);
    timer_start();
    sti();
    pit2_wait();                                /* settle */
    t0 = timer_ticks();
    if (tsc) c0 = rdtsc();
    for (i = 0; i < WINDOWS; i++)
        pit2_wait();
    t1 = timer_ticks();
    if (tsc) c1 = rdtsc();
    cli();
    timer_stop();
    pic_init(0x08, 0x70, (u16)bi->pic_mask);
    expect = (u32)(1024ull * WINDOWS * 54925 / 1000000);
    if (tsc)
        mhz = (u32)(c1 - c0) / (WINDOWS * 54925u);   /* fits in 32 bits below 4 GHz */
    kprintf("GLOS-RING0 ticks=%u window_ms=%u expect=%u spurious=%u tsc_mhz=%u\n",
            t1 - t0, WINDOWS * 54925 / 1000, expect, timer_spurious(), mhz);
    loader_bi->result = 0;
    leave_to_loader(0, bi->pd_phys);
}
