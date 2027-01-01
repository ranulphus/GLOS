/* The start count (the native rescue: docs/v1/native-dos.md, hosted mode's end, step 2's item 1; the loader's side is
 * loader/main.c's read_starts). STARTS in GLOS's folder is one sector, "GLOS-STARTS count=N" and spaces, made here so
 * that the loader only ever overwrites it in place (ROSS's rule: no cluster allocated by the loader, for a start that
 * dies mid-write and the P3's disk history). The loader counts each start of the usual kernel; this sets it back to 0
 * once GLOS has run two minutes. After two starts that never got there the loader starts GLOSK.PRV instead and says
 * so (BI_F_OTHERKERNEL): then the count is left as it is, so that the next starts are GLOSK.PRV's too, until `glos boot
 * usual` sets it to 0 (the usual kernel mended). A kernel BOOTNEXT named for one start leaves it be as well. */
#include <string.h>

#include "glos/bootinfo.h"
#include "kcfg.h"
#include "arch.h"
#include "kmod.h"
#include "kfile.h"
#include "cache.h"
#include "kprintf.h"
#include "power.h"
#include "nic.h"
#include "panicsave.h"
#include "sched.h"
#include "starts.h"
#include "timer.h"
#include "update.h"
#include "vm.h"

#define UP_TICKS (120u * 1024u)                 /* two minutes */
#define RCV_SIZE (3u << 20)                     /* GLOSK.RCV: the kernel image's ceiling (one page table's 768 pages) */
#define RCV_SPARE (32u << 20)                   /* ... made only where 32 MB stay free after it */

/* GLOSK.RCV in GLOS's folder: a file the loader writes a kernel received over COM1 into, in place (XMODEM; the
   loader never allocates a cluster: ROSS's rule), made once, 3 MB of zeros, after a start's first two minutes.
   Taken by `glos kernel keep GLOSK.RCV`: made again by a later start. (Loop A's native images have it already.) */
static void rcv_make(const char *home)
{
    char rcv[96], one[1];
    ksnprintf(rcv, sizeof rcv, "%s\\GLOSK.RCV", home);
    if (kfile_read(rcv, one, 1) > 0)
        return;
    kprintf("GLOS-BOOT rcv made=%s\n", kfile_size_set(rcv, RCV_SIZE, RCV_SPARE) == 0 ? "yes" : "no");
}

static char path[96];
static volatile u32 count = (u32)-1;           /* as the loader left it this start; -1 none */

static int put(u32 n)                           /* the one sector: 0, or -1 */
{
    char s[512];
    memset(s, ' ', sizeof s);
    s[510] = '\r', s[511] = '\n';
    ksnprintf(s, 40, "GLOS-STARTS count=%u", n);
    s[strlen(s)] = ' ';
    return kfile_write(path, s, sizeof s) == 0 ? 0 : -1;
}

/* (loadable drivers, K3's bench proofs: docs/v1/loadable-drivers-plan.md) NETRESC.TXT in GLOS's folder, a number of
   seconds (30-119): if by then no network card is claimed, this start restarts the PC before its two-minute mark.
   Two such starts and the loader starts GLOSK.PRV (the start count: loader/main.c's read_starts), whose card works:
   a bench whose card a new kernel can't drive comes back on its own, reachable over the network. The usual kernel's
   alone (GLOSK.PRV's start never restarts: no loop). A bench aid, the file put there for a proof and taken away
   after; nothing else reads it. */
static void rescue_check(const char *home)
{
    char path[96], b[16];
    u32 secs = 0, at;
    int n, i;
    if (vm.bi->flags & BI_F_OTHERKERNEL)
        return;
    ksnprintf(path, sizeof path, "%s\\NETRESC.TXT", home);
    if ((n = kfile_read(path, b, sizeof b - 1)) <= 0)
        return;
    for (i = 0; i < n && b[i] >= '0' && b[i] <= '9'; i++)
        secs = secs * 10 + (u32)(b[i] - '0');
    if (secs < 30 || secs >= 120) {
        kprintf("GLOS-NET rescue off: NETRESC.TXT wants 30 to 119 seconds, not %u\n", secs);
        return;
    }
    kprintf("GLOS-NET rescue armed: a restart at %us if no network card is claimed by then\n", secs);
    at = secs * 1024u;
    while ((s32)(timer_ticks() - at) < 0)
        thread_sleep_until(at);
    if (nic0)
        return;
    kprintf("GLOS-NET rescue: no network card claimed in %us: restarting (two such starts: GLOSK.PRV)\n", secs);
    thread_sleep_until(timer_ticks() + 3u * 1024u);     /* (the volumes' writes out first: U7's second) */
    power_flush("rescue");
    kprintf_flush(1);
    vm_quiet_for_reset();
    cpu_reboot();
}

static void runner(void *arg)
{
    char s[513], home[80];
    const char *p;
    int n, made = 0;
    (void)arg;
    while (!kcfg_settled())                     /* (GLOS's own files: after GLOS.CFG's first read) */
        thread_sleep_until(timer_ticks() + 256);
    vm_glos_home(home, sizeof home);
    panic_save_arm(home);                       /* (UP3: the last start's panic kept; PANIC.DAT ready for this one's) */
    ksnprintf(path, sizeof path, "%s\\STARTS", home);
    n = kfile_read(path, s, 512);
    if (n != 512 || strncmp(s, "GLOS-STARTS ", 12)) {
        count = 0;
        kprintf("GLOS-BOOT starts made=%s\n", put(0) == 0 ? "yes" : "no");
        made = 1;
    } else {
        s[512] = 0;
        p = strstr(s, "count=");
        count = 0;
        for (p = p ? p + 6 : ""; *p >= '0' && *p <= '9'; p++)
            count = count * 10 + (u32)(*p - '0');
        kprintf("GLOS-BOOT starts count=%u kernel=%s\n", count,
                (vm.bi->flags & BI_F_OTHERKERNEL) ? "other" : "usual");
    }
    rescue_check(home);
    while ((s32)(timer_ticks() - UP_TICKS) < 0)
        thread_sleep_until(UP_TICKS);
    /* (two minutes up: the count back to 0 for the usual kernel (GLOSK.PRV's, or BOOTNEXT's, leaves it be); and
       GLOSK.RCV made if it isn't there, now that the start has settled: 3 MB written while a PC starts was in
       everything's way, a cable's member typed at lost keys in Loop A, 2026-12-10) */
    update_two_minutes();                       /* (a release's kernel up two minutes: kept, update.c) */
    if (!made && !(vm.bi->flags & BI_F_OTHERKERNEL) && count && put(0) == 0) {
        kprintf("GLOS-BOOT starts count=0: up two minutes\n");
        count = 0;
    }
    rcv_make(home);
    thread_exit();
}

void starts_start(void)
{
    thread_create("starts", PRIO_BULK, runner, 0);
}

/* (the owner, 2026-12-20) A deliberate end (sshd.c's end_go: glos reboot, the Start menu's Restart, glos restart,
   glos exit): a start of the usual kernel that answered it ends well, so its count goes back to 0 as two minutes up
   sets it. Two quick restarts of a kernel that answers were taken for two starts that died and the next start was
   GLOSK.PRV's (nearly: DOS-GL's reboots 53 s apart on t42pro, 12-20). A rescue restart (NETRESC), a crash, a hang
   and a release's restart into its kernel never come here: they still count. */
void starts_deliberate(void)
{
    if (!path[0] || (vm.bi->flags & BI_F_OTHERKERNEL) || count == (u32)-1 || !count)
        return;
    /* (2027-01-01, DOS-GL on athlon64: glos reboot --force after a disk stall hung for good in here, the count's
       write queued behind the stuck drive, in sshd's thread: every ssh closed after, and ROSS's bounded flush never
       reached) With a disk command in flight (disk_busy: the BIOS inside the cache's INT 13h, another thread's IDE
       hold) the count is left as it is, and said: the end goes on. Only a start's first two minutes lose by it
       (their end still counts as one that died). */
    if (disk_busy()) {
        kprintf("GLOS-BOOT starts count=%u kept: a disk command is in flight (the end goes on)\n", count);
        return;
    }
    if (put(0) == 0) {
        count = 0;
        kprintf("GLOS-BOOT starts count=0: a deliberate restart\n");
    }
}

int starts_usual(void)
{
    if (!path[0] || put(0) != 0)
        return -1;
    count = 0;
    kprintf("GLOS-BOOT starts count=0: glos boot usual\n");
    return 0;
}

u32 starts_stat(char *b, u32 room)
{
    char prv[110], one[4];
    int has_prv;
    if (!path[0])
        return (u32)ksnprintf(b, room, "boot starts=none (no start count before a native start's first two minutes)\n");
    memcpy(prv, path, strlen(path) - 6);        /* (GLOS's folder, its backslash kept: no %.* in ksnprintf) */
    strcpy(prv + strlen(path) - 6, "GLOSK.PRV");
    has_prv = kfile_read(prv, one, 1) > 0;
    return (u32)ksnprintf(b, room, "boot kernel=%s starts=%u previous=%s\n",
                          (vm.bi->flags & BI_F_OTHERKERNEL) ? "other" : "GLOSK.BIN", count == (u32)-1 ? 0 : count,
                          has_prv ? "GLOSK.PRV" : "none");
}

/* ---- glos kernel try / keep: a new kernel tried once, then made the usual one with the one before kept as GLOSK.PRV
   (the native rescue's way to change a kernel from afar: SFTP it into GLOS's folder as GLOSK.NEW, `glos kernel try
   GLOSK.NEW`, glos reboot; if it never comes up, the next start is the usual kernel's; if it does, `glos kernel keep
   GLOSK.NEW`). */

static int in_folder(char *out, u32 room, const char *name)       /* GLOS's folder's NAME: 0, -1 a bad name */
{
    char home[80];
    u32 i, dot = 0;
    if (!name[0] || strlen(name) > 12)
        return -1;
    for (i = 0; name[i]; i++) {
        if (name[i] == '\\' || name[i] == '/' || name[i] == ':' || name[i] == ' ')
            return -1;
        dot += name[i] == '.';
    }
    if (dot != 1)
        return -1;
    vm_glos_home(home, sizeof home);
    ksnprintf(out, room, "%s\\%s", home, name);
    for (i = (u32)strlen(home) + 1; out[i]; i++)
        if (out[i] >= 'a' && out[i] <= 'z')
            out[i] = (char)(out[i] - 32);
    return 0;
}

static int there(const char *path)
{
    char one[4];
    return kfile_read(path, one, 1) > 0;
}

int kernel_try(const char *name, const char *opt, char *why, u32 room)
{
    static const char *const opts[] = { "normal", "safe", "safe-text", "text", "verbose", "dashboard", "desktop",
                                        "console", 0 };     /* (2027-01-01: the dashboard's D1's three) */
    char k[110], next[110], line[64], home[80];
    u32 i;
    if (in_folder(k, sizeof k, name) != 0 || !there(k)) {
        ksnprintf(why, room, "%s isn't a kernel in GLOS's folder", name);
        return -1;
    }
    for (i = 0; opt && opt[0] && opts[i] && strcmp(opts[i], opt); i++) ;
    if (opt && opt[0] && !opts[i]) {
        ksnprintf(why, room, "%s isn't a start's option (normal, safe, safe-text, text, verbose, dashboard, desktop, console)", opt);
        return -1;
    }
    vm_glos_home(home, sizeof home);
    ksnprintf(next, sizeof next, "%s\\BOOTNEXT", home);
    ksnprintf(line, sizeof line, "glos %s%s%s\r\n", opt && opt[0] ? opt : "", opt && opt[0] ? " " : "",
              strrchr(k, '\\') + 1);
    if (kfile_write(next, line, (u32)strlen(line)) != 0) {
        ksnprintf(why, room, "BOOTNEXT couldn't be written");
        return -1;
    }
    kprintf("GLOS-BOOT kernel try=%s option=%s\n", strrchr(k, '\\') + 1, opt && opt[0] ? opt : "normal");
    return 0;
}

int kernel_keep(const char *name, char *why, u32 room)
{
    char k[110], bin[110], prv[110], home[80];
    if (in_folder(k, sizeof k, name) != 0 || !there(k)) {
        ksnprintf(why, room, "%s isn't a kernel in GLOS's folder", name);
        return -1;
    }
    vm_glos_home(home, sizeof home);
    ksnprintf(bin, sizeof bin, "%s\\GLOSK.BIN", home);
    ksnprintf(prv, sizeof prv, "%s\\GLOSK.PRV", home);
    if (!strcmp(strrchr(k, '\\') + 1, "GLOSK.BIN")) {
        ksnprintf(why, room, "GLOSK.BIN is the usual kernel already");
        return -1;
    }
    if (!strcmp(strrchr(k, '\\') + 1, "GLOSK.PRV")) {     /* (the previous one back: the two swapped) */
        char tmp[110];
        ksnprintf(tmp, sizeof tmp, "%s\\GLOSK.SWP", home);
        kfile_unlink(tmp);
        if (kfile_rename(bin, tmp) != 0 || kfile_rename(prv, bin) != 0 || kfile_rename(tmp, prv) != 0) {
            ksnprintf(why, room, "the swap failed: see GLOS's folder (GLOSK.SWP)");
            return -1;
        }
    } else {
        if (there(prv) && kfile_unlink(prv) != 0) {
            ksnprintf(why, room, "GLOSK.PRV couldn't be taken away");
            return -1;
        }
        if (there(bin) && kfile_rename(bin, prv) != 0) {
            ksnprintf(why, room, "GLOSK.BIN couldn't become GLOSK.PRV");
            return -1;
        }
        if (kfile_rename(k, bin) != 0) {
            kfile_rename(prv, bin);             /* (the usual one put back) */
            ksnprintf(why, room, "%s couldn't become GLOSK.BIN (the usual one kept)", strrchr(k, '\\') + 1);
            return -1;
        }
    }
    if (!strcmp(strrchr(k, '\\') + 1, "GLOSK.RCV")) {    /* (the received one: GLOSK.RCV's 3 MB cut to the
                                                   image's own length, its header's file_size) */
        u32 hdr[4], len;
        if (kfile_read(bin, hdr, sizeof hdr) == (int)sizeof hdr && hdr[2] >= 24 && hdr[2] <= RCV_SIZE) {
            len = kpack_after_image(bin, RCV_SIZE);     /* (loadable drivers: the pack after the image, its trailer) */
            kfile_size_set(bin, len ? len : hdr[2], 0);
        }
    }
    if (path[0])
        put(0);
    count = 0;
    kprintf("GLOS-BOOT kernel keep=%s: GLOSK.BIN now, the one before GLOSK.PRV\n", strrchr(k, '\\') + 1);
    return 0;
}
