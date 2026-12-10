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
#include "kfile.h"
#include "kprintf.h"
#include "sched.h"
#include "starts.h"
#include "timer.h"
#include "vm.h"

#define UP_TICKS (120u * 1024u)                 /* two minutes */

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
    int n;
    (void)arg;
    while (!kcfg_settled())                     /* (GLOS's own files: after GLOS.CFG's first read) */
        thread_sleep_until(timer_ticks() + 256);
    vm_glos_home(home, sizeof home);
    ksnprintf(path, sizeof path, "%s\\STARTS", home);
    n = kfile_read(path, s, 512);
    if (n != 512 || strncmp(s, "GLOS-STARTS ", 12)) {
        count = 0;
        kprintf("GLOS-BOOT starts made=%s\n", put(0) == 0 ? "yes" : "no");
        thread_exit();
    }
    s[512] = 0;
    p = strstr(s, "count=");
    count = 0;
    for (p = p ? p + 6 : ""; *p >= '0' && *p <= '9'; p++)
        count = count * 10 + (u32)(*p - '0');
    kprintf("GLOS-BOOT starts count=%u kernel=%s\n", count, (vm.bi->flags & BI_F_OTHERKERNEL) ? "other" : "usual");
    if (vm.bi->flags & BI_F_OTHERKERNEL)        /* (GLOSK.PRV's, or BOOTNEXT's: the count left be) */
        thread_exit();
    while ((s32)(timer_ticks() - UP_TICKS) < 0)
        thread_sleep_until(UP_TICKS);
    if (count && put(0) == 0) {
        kprintf("GLOS-BOOT starts count=0: up two minutes\n");
        count = 0;
    }
    thread_exit();
}

void starts_start(void)
{
    if (vm.bi->flags & BI_F_NATIVE)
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
