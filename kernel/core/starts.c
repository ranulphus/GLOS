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
#include "kmod.h"
#include "kfile.h"
#include "kprintf.h"
#include "sched.h"
#include "starts.h"
#include "timer.h"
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

static void runner(void *arg)
{
    char s[513], home[80];
    const char *p;
    int n, made = 0;
    (void)arg;
    while (!kcfg_settled())                     /* (GLOS's own files: after GLOS.CFG's first read) */
        thread_sleep_until(timer_ticks() + 256);
    vm_glos_home(home, sizeof home);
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
    while ((s32)(timer_ticks() - UP_TICKS) < 0)
        thread_sleep_until(UP_TICKS);
    /* (two minutes up: the count back to 0 for the usual kernel (GLOSK.PRV's, or BOOTNEXT's, leaves it be); and
       GLOSK.RCV made if it isn't there, now that the start has settled: 3 MB written while a PC starts was in
       everything's way, a cable's member typed at lost keys in Loop A, 2026-12-10) */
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
    static const char *const opts[] = { "normal", "safe", "safe-text", "text", "verbose", 0 };
    char k[110], next[110], line[64], home[80];
    u32 i;
    if (in_folder(k, sizeof k, name) != 0 || !there(k)) {
        ksnprintf(why, room, "%s isn't a kernel in GLOS's folder", name);
        return -1;
    }
    for (i = 0; opt && opt[0] && opts[i] && strcmp(opts[i], opt); i++) ;
    if (opt && opt[0] && !opts[i]) {
        ksnprintf(why, room, "%s isn't a start's option (normal, safe, safe-text, text, verbose)", opt);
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
        u32 hdr[4], len = 0;
        if (kfile_read(bin, hdr, sizeof hdr) == (int)sizeof hdr && hdr[2] >= 24 && hdr[2] <= RCV_SIZE) {
            u32 at = (hdr[2] + 3) & ~3u;        /* (loadable drivers: the pack after the image, then its trailer) */
            struct kpack_head ph;
            struct kpack_trailer t;
            len = hdr[2];
            if (kfile_read_at(bin, at, &ph, sizeof ph, 0) == (int)sizeof ph && ph.magic == KPACK_MAGIC
                && ph.bytes <= RCV_SIZE - at - sizeof t
                && kfile_read_at(bin, at + ph.bytes, &t, sizeof t, 0) == (int)sizeof t && t.magic == KPACK_TRAILER
                && t.off == at && t.len == ph.bytes)
                len = at + ph.bytes + sizeof t;
            kfile_size_set(bin, len, 0);
        }
    }
    if (path[0])
        put(0);
    count = 0;
    kprintf("GLOS-BOOT kernel keep=%s: GLOSK.BIN now, the one before GLOSK.PRV\n", strrchr(k, '\\') + 1);
    return 0;
}
