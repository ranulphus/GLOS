/* The serial console (the native rescue: docs/v1/native-dos.md, hosted mode's end, step 2's item 1; the owner's
 * choice, 2026-12-09: the way back in after a failed start is the PC's own ports, not a network card whose driver
 * may be what broke). GLOS's shell as a plain terminal on a COM port, 115,200 baud, 8N1, no flow control: a
 * terminal program on another PC (PuTTY, minicom, screen) over a null-modem cable. Started by `glos console COMn`
 * (stopped by `glos console off`), and by a safe start on COM1 (main.c). While COM1 is the console the kernel's log
 * stays in memory (uart.c's app line: `glos log` has it), as it does for the cable link. No login: the cable is the
 * PC's own, as its keyboard is. EXIT ends the session; a new one starts, as at the PC's own screen. */
#include <string.h>

#include "glos/bootinfo.h"
#include "io.h"
#include "kprintf.h"
#include "line.h"
#include "sched.h"
#include "scon.h"
#include "shsess.h"
#include "timer.h"
#include "uart.h"
#include "vm.h"

static struct {
    int h;                                      /* the line (line.h) */
    u32 com;                                    /* COMn, 0: no console */
    struct shsess *s;
    struct waitq q;
    volatile u8 woke, stop;
} sc;

static void line_kick(void) { sc.woke = 1, thread_wake(&sc.q); }      /* (interrupts off: the line's interrupt) */

static void sess_kick(void *arg)                /* (the session's thread: something to read, or its end) */
{
    u32 f = irq_save();
    (void)arg;
    sc.woke = 1;
    thread_wake(&sc.q);
    irq_restore(f);
}

static void say(const char *t)
{
    u32 n = (u32)strlen(t), room = line_room(sc.h);
    line_write(sc.h, (const u8 *)t, n < room ? n : room);
}

static void scon_thread(void *arg)
{
    static u8 in[256], out[512];
    char hello[96];
    u32 n, room, f;
    int code;
    (void)arg;
    ksnprintf(hello, sizeof hello, "\r\nGLOS's serial console on COM%u. EXIT starts a new session.\r\n", sc.com);
    say(hello);
    while (!sc.stop) {
        if (!sc.s && !(sc.s = shsess_new(80, 24, sess_kick, 0))) {
            thread_sleep_until(timer_ticks() + 1024);   /* (no memory just now: again in a second) */
            continue;
        }
        while ((n = line_read(sc.h, in, sizeof in)) != 0)
            shsess_write(sc.s, in, n);          /* (what the session has no room for is lost, as SSH's) */
        while ((room = line_room(sc.h)) != 0
               && (n = shsess_read(sc.s, 0, out, room < sizeof out ? room : sizeof out)) != 0)
            line_write(sc.h, out, n);
        if (shsess_ended(sc.s, &code) && !shsess_waiting(sc.s)) {
            shsess_free(sc.s);
            sc.s = 0;
            say("\r\n");
            continue;
        }
        f = irq_save();
        if (!sc.woke && !sc.stop)
            thread_wait(waitq_named(&sc.q, "keys"), timer_ticks() + 128);    /* (and an eighth of a second: room to send again) */
        sc.woke = 0;
        irq_restore(f);
    }
    if (sc.s)
        shsess_free(sc.s);
    sc.s = 0;
    say("\r\nGLOS's serial console: off.\r\n");
    while (!line_idle(sc.h))                    /* (its last words out before the port goes) */
        thread_sleep_until(timer_ticks() + 8);
    line_close(sc.h);
    kprintf("GLOS-CONSOLE serial off com=%u\n", sc.com);
    sc.com = 0;
    thread_exit();
}

int scon_start(u32 com)
{
    struct uart_setup su;
    int r;
    if (sc.com)
        return -2;
    if (com < 1 || com > 4)
        return -1;
    memset(&su, 0, sizeof su);
    su.com = com, su.baud = 115200, su.bits = 8, su.parity = UART_PARITY_NONE, su.stop = 1;
    su.flow = UART_FLOW_NONE;
    if ((r = line_open(com, &su, line_kick, &sc.h)) != 0) {
        kprintf("GLOS-CONSOLE serial com=%u refused=%d\n", com, r);
        return r;
    }
    sc.com = com, sc.stop = 0, sc.woke = 0, sc.s = 0;
    if (!thread_create("console", PRIO_NORMAL, scon_thread, 0)) {
        line_close(sc.h);
        sc.com = 0;
        return -4;
    }
    kprintf("GLOS-CONSOLE serial on com=%u baud=115200\n", com);
    return 0;
}

void scon_stop(void)
{
    u32 f = irq_save();
    sc.stop = 1;
    thread_wake(&sc.q);
    irq_restore(f);
}

u32 scon_com(void) { return sc.stop ? 0 : sc.com; }

/* A safe start's way back in (the native rescue; the owner's choice, 2026-12-09: the PC's own ports, not a network
   card whose driver may be what broke): the serial console on COM1, or on COM2 where the cable link has COM1; and,
   with no cable link set ([net] cable), one started as its server on COM2 (SLIP), else on LPT1 (PLIP), whichever
   the BIOS lists (40:00h, 40:08h) and the console hasn't taken: SSH and SFTP then reach the PC with no network
   card's driver. Before net_start (main.c). The console's COM number, 0 for none. */
u32 scon_rescue(struct bootinfo *bi)
{
    u32 com = 1, i;
    int has[4], lpt1 = vm_rd16(0x408) != 0;

    for (i = 0; i < 4; i++)
        has[i] = vm_rd16(0x400 + 2 * i) != 0;
    if (bi->cable_role && bi->cable_com == 1)
        com = has[1] ? 2 : 0;
    else if (!has[0])
        com = has[1] ? 2 : 0;
    if (!bi->cable_role) {
        if (has[1] && com != 2)
            bi->cable_role = BI_CABLE_SERVER, bi->cable_com = 2, bi->cable_baud = 0;
        else if (lpt1)
            bi->cable_role = BI_CABLE_SERVER, bi->cable_com = 17, bi->cable_baud = 0;
    }
    kprintf("GLOS-RESCUE safe start: console=%s%u cable=%s%u\n", com ? "COM" : "none", com,
            !bi->cable_role ? "none" : bi->cable_com >= 17 ? "LPT" : "COM",
            !bi->cable_role ? 0 : bi->cable_com >= 17 ? bi->cable_com - 16 : bi->cable_com);
    return com;
}
