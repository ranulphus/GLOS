/* GLOS's COMMAND.COM, the kernel's side (docs/v1/shell.md, step S4c; apps/command/command.asm is the program).
 *
 * A DOS program that shells out (COMMAND /C line, the C library's system(), a "DOS shell" in its menu) starts
 * COMSPEC, which under GLOS is a small real-mode program of GLOS's own. It has no interpreter in it: it tells
 * the kernel it has begun and then asks, again and again, what to do next, as the resident stub does:
 *
 *   BEGIN  AX 1, BX its block's offset in its segment, DX:CX a block of memory for its children's environment
 *          (DX its segment, CX its paragraphs; 0: none), SI:DI one for the DOS calls' data (paths, a file's
 *          bytes: at least 1 KB). -> AX 0, or 1 (no session can be had)
 *   NEXT   AX 2, EBX how the last thing ended (FFFFFFFFh nothing, FFFFFFFEh a DOS call was made, else a
 *          program's: the word INT 21h 4Dh gave, or 10000h and DOS's error if it could not be started)
 *          -> AX 1 start the program in the block (EXEC, its child), 2 nothing yet (HLT, then ask again),
 *             3 make the DOS call in the block, 4 clear the screen (CLS), 0 leave with the block's exit code
 *
 * Both by the stub's own instruction (ARPL, an invalid opcode in V86 mode) with "GCMD" after it, which the
 * kernel takes from any real-mode program (vm/v86.c).
 *
 * Each COMMAND.COM that runs has a shell session of the ordinary kind (shsess.c) whose DOS calls it makes
 * (dos.c: requests say whose they are), whose programs it starts, and whose output goes through its own
 * handles 1 and 2. They nest, a program started by one shelling out in its turn: a stack. One that has gone
 * without leaving through here (killed) is found out when the one below it, or the resident stub, next asks.
 *
 * (N6g.3) A COMMAND.COM runs in the system VM or in a native machine (ndm.c): its host, struct cmdhost (its memory,
 * its DOS's current program, its wake). Each host has its own stack (the entries of cmds[] that are its, in the
 * order they began). The system VM's calls are made through dos.c's one drain, as before; a machine's on its own
 * thread through a drain of its own (dos_next_own), so its programs, files and handles are its own DOS's. */
#include <string.h>

#include "bdisk.h"
#include "cmdcom.h"
#include "glos/bootinfo.h"
#include "dos.h"
#include "io.h"
#include "kcfg.h"
#include "kprintf.h"
#include "mm.h"
#include "shsess.h"
#include "vm.h"

#define CMD_MAX 12                      /* (every host's together: the system VM's and the machines') */

/* The program's block (command.asm's `blk`). */
#define B_REGS  0                       /* nine words: AX BX CX DX SI DI DS ES, FLAGS back */
#define B_PATH  18                      /* EXEC: the program, ASCIIZ (80) */
#define B_TAIL  98                      /* ... its command tail: length, text, CR (130) */
#define B_ENV   228                     /* ... its environment's segment (0: a copy of COMMAND.COM's) */
#define B_CODE  230                     /* the exit code to leave with */
#define B_BREAK 231                     /* set by its Ctrl+C handler: a batch file goes no further */

struct cmdcom {
    u16 psp;                            /* the program's PSP, which is its segment */
    u16 blk;
    u16 env_seg, env_paras;
    u16 xfer_seg, xfer_paras;           /* its own buffer for the DOS calls (dos.c) */
    struct shsess *sess;
    volatile u8 exec;                   /* 1: a program waits to be started; 2: it runs; 3: it has ended */
    volatile u8 ended;                  /* the session has ended: leave when its last DOS call is made */
    volatile u8 clear;                  /* CLS: 1 the screen is to be cleared, 2 the program is told to */
    u32 result;
    char path[80], tail[128];
    u8 longtail;                        /* (2026-12-11) its line was longer than DOS's 126: the tail's length 127, the
                                           whole line in its environment's CMDLINE (Windows 9x's way, agent.c's) */
    char *env;                          /* the program's environment (NAME=VALUE strings, a NUL after the last) */
    u32 env_len;
    const struct cmdhost *host;         /* (N6g.3) where it runs; 0: a free entry */
    u32 seq;                            /* ... its place in its host's stack (later: higher) */
    struct dos_drain drain;             /* ... a machine's: the request under way */
};

static struct cmdcom cmds[CMD_MAX];
static u32 seq_next;

/* The system VM as a host: its first megabyte and the HMA's wrap, its DOS's PSP, its thread's kick. */
static u8 *sys_at(void *ctx, u32 lin, u32 n)
{
    (void)ctx;
    return lin + n <= 0x110000u && lin + n >= lin ? vm_ptr(lin) : 0;
}

static u16 sys_psp(void *ctx) { (void)ctx; return vm_current_psp(); }
static void sys_wake(void *ctx) { (void)ctx; vm_kick(); }
static const struct cmdhost sys_host = { sys_at, sys_psp, sys_wake, 0, 0 };

static u32 rd8(const struct cmdhost *h, u32 lin)
{
    u8 *p = h->at(h->ctx, lin, 1);
    return p ? *p : 0;
}

static u32 rd16(const struct cmdhost *h, u32 lin) { return rd8(h, lin) | rd8(h, lin + 1) << 8; }

static void wr8(const struct cmdhost *h, u32 lin, u32 v)
{
    u8 *p = h->at(h->ctx, lin, 1);
    if (p)
        *p = (u8)v;
}

static void put(const struct cmdhost *h, u32 lin, const void *src, u32 n)
{
    u32 i;
    for (i = 0; i < n; i++)
        wr8(h, lin + i, ((const u8 *)src)[i]);
}

/* The host's COMMAND.COM on top (the last to begin), or 0; and how many it has. */
static struct cmdcom *top(const struct cmdhost *h)
{
    struct cmdcom *t = 0;
    int i;
    for (i = 0; i < CMD_MAX; i++)
        if (cmds[i].host == h && (!t || cmds[i].seq > t->seq))
            t = &cmds[i];
    return t;
}

static int depth(const struct cmdhost *h)
{
    int i, n = 0;
    for (i = 0; i < CMD_MAX; i++)
        n += cmds[i].host == h;
    return n;
}

/* A request posted for one of a machine's COMMAND.COMs: that machine woken (dos.c, interrupts off). */
static void via_kick(void *via)
{
    struct cmdcom *c = via;
    if (c->host && c->host != &sys_host)
        c->host->wake(c->host->ctx);
}

static void drop(struct cmdcom *c)
{
    if (c->sess)
        shsess_free(c->sess);                   /* (first: nothing more is asked of DOS for it) */
    if (c->host == &sys_host)
        dos_vm_gone(c);
    else
        dos_own_gone(&c->drain, c);
    if (c->env)
        kfree(c->env);
    memset(c, 0, sizeof *c);
}

/* Those on top that are not the program asking now (they went without leaving), dropped: the one that asks,
   or 0. psp 0: all of them (the resident stub asks: nothing of DOS's runs). */
static struct cmdcom *top_for(const struct cmdhost *h, u16 psp)
{
    struct cmdcom *t;
    while ((t = top(h)) != 0 && (!psp || t->psp != psp)) {
        kprintf("GLOS-COMMAND gone psp=%04x\n", t->psp);
        drop(t);
    }
    return t;
}

void cmdcom_stub_asks(void)
{
    if (top(&sys_host))
        top_for(&sys_host, 0);
}

static void ended(void *arg)            /* the session's kick: something to tell, or its end (its thread) */
{
    struct cmdcom *c = arg;
    int code;
    u32 f = irq_save();
    if (c->sess && shsess_ended(c->sess, &code))
        c->ended = 1;
    if (c->host)
        c->host->wake(c->host->ctx);
    irq_restore(f);
}

static int begin(const struct cmdhost *h, struct trapframe *tf)
{
    u16 psp = h->psp(h->ctx);
    u32 tail = (u32)psp * 16 + 0x80, env = rd16(h, (u32)psp * 16 + 0x2C) << 4, n = rd8(h, tail), i = 0, e = 0;
    char line[130], *block;
    struct cmdcom *c = 0, *t;
    int mode = 0;
    while ((t = top(h)) != 0) {         /* those on top that are not its ancestors have gone */
        u16 up = psp;
        int d, found = 0;
        for (d = 0; d < 32 && !found; d++) {
            u16 parent = (u16)rd16(h, (u32)up * 16 + 0x16);
            if (!parent || parent == up)
                break;
            up = parent;
            found = up == t->psp;
        }
        if (found)
            break;
        kprintf("GLOS-COMMAND gone psp=%04x\n", t->psp);
        drop(t);
    }
    for (i = 0; i < CMD_MAX && !c; i++)
        if (!cmds[i].host)
            c = &cmds[i];
    i = 0;
    if (!c || n > 127 || (tf->edi & 0xFFFF) < 64 || !(tf->esi & 0xFFFF))
        return 1;
    while (i < n && (rd8(h, tail + 1 + i) == ' ' || rd8(h, tail + 1 + i) == '\t'))
        i++;
    while (i + 1 < n && rd8(h, tail + 1 + i) == '/') {     /* its switches: /C and /K say a line follows */
        u8 sw = (u8)(rd8(h, tail + 2 + i) | 32);
        if (sw == 'c' || sw == 'k') {
            mode = sw == 'c' ? 1 : 2;
            i += 2;
            break;
        }
        while (i < n && rd8(h, tail + 1 + i) != ' ' && rd8(h, tail + 1 + i) != '\t')
            i++;
        while (i < n && (rd8(h, tail + 1 + i) == ' ' || rd8(h, tail + 1 + i) == '\t'))
            i++;
    }
    for (e = 0; i < n; i++)
        line[e++] = (char)rd8(h, tail + 1 + i);
    line[e] = 0;
    for (e = 0; env && e < 8192 && (rd8(h, env + e) || (e && rd8(h, env + e - 1))); e++)
        ;                               /* its environment: strings to a second NUL */
    if (!(block = kmalloc(e + 2)))
        return 1;
    for (i = 0; i < e; i++)
        block[i] = (char)rd8(h, env + i);
    block[e] = block[e + 1] = 0;
    dos_set_via_kick(via_kick);
    memset(c, 0, sizeof *c);
    c->host = h;                        /* (taken before the session starts: its thread may ask at once) */
    c->seq = ++seq_next;
    c->psp = psp;
    c->blk = (u16)tf->ebx;
    c->env_seg = (u16)tf->edx;
    c->env_paras = (u16)tf->ecx;
    c->xfer_seg = (u16)tf->esi;
    c->xfer_paras = (u16)tf->edi;
    c->sess = shsess_cmd(c, mode ? line : 0, mode != 1, block, (u32)c->xfer_paras * 16,
                         depth(h) == 1 ? h->pre : 0, ended, c);    /* (N6g.4: a machine's first: its AUTOEXECs) */
    kfree(block);
    if (!c->sess) {
        memset(c, 0, sizeof *c);
        return 1;
    }
    kprintf("GLOS-COMMAND begin psp=%04x depth=%d mode=%s%s\n", psp, depth(h), mode == 1 ? "/C" : mode == 2 ? "/K"
            : "shell", h == &sys_host ? "" : " machine");
    return 0;
}

/* (N6g.3) A machine's COMMAND.COM: its session's next DOS call into its block (B_REGS), from its own drain. */
static int own_call(struct cmdcom *c, int ran, u32 base)
{
    const struct cmdhost *h = c->host;
    u32 bytes = (u32)c->xfer_paras * 16;
    u8 *buf = h->at(h->ctx, (u32)c->xfer_seg * 16, bytes);
    struct dos_regs r;
    u16 v[8];

    r.ax = (u16)rd16(h, base + B_REGS), r.bx = (u16)rd16(h, base + B_REGS + 2), r.cx = (u16)rd16(h, base + B_REGS + 4);
    r.dx = (u16)rd16(h, base + B_REGS + 6), r.si = (u16)rd16(h, base + B_REGS + 8);
    r.di = (u16)rd16(h, base + B_REGS + 10), r.ds = (u16)rd16(h, base + B_REGS + 12);
    r.es = (u16)rd16(h, base + B_REGS + 14), r.flags = (u16)rd16(h, base + B_REGS + 16);
    if (!dos_next_own(&c->drain, c, ran, &r, c->xfer_seg, buf, bytes))
        return 0;
    v[0] = r.ax, v[1] = r.bx, v[2] = r.cx, v[3] = r.dx, v[4] = r.si, v[5] = r.di, v[6] = r.ds, v[7] = r.es;
    put(h, base + B_REGS, v, sizeof v);
    return 1;
}

static int owes(struct cmdcom *c)               /* a request of its session's is under way or waits */
{
    return c->host == &sys_host ? dos_vm_pending_for(c) : dos_own_pending(&c->drain, c);
}

static u32 next(struct cmdcom *c, u32 result)
{
    const struct cmdhost *h = c->host;
    u32 base = (u32)c->psp * 16 + c->blk, i;
    int ran = result == 0xFFFFFFFEu, code = 0;
    if (rd8(h, base + B_BREAK)) {               /* Ctrl+C while the calls were its own */
        wr8(h, base + B_BREAK, 0);
        shsess_cmd_stop(c->sess);
    }
    if (c->exec == 2 && !ran && result != 0xFFFFFFFFu) {    /* its program has ended */
        if (!(result & 0x10000) && (result & 0xFF00) == 0x0100)
            shsess_cmd_stop(c->sess);           /* (ended by Ctrl+C: INT 21h 4Dh's AH 1) */
        c->result = result;
        c->exec = 3;
        shsess_cmd_wake(c->sess);
    }
    if (c->clear == 2) {                        /* (it has cleared the screen) */
        c->clear = 0;
        shsess_cmd_wake(c->sess);
    }
    if (h == &sys_host) {
        bdisk_vm_turn();                        /* (S5) disks' sectors for a DISK this COMMAND.COM's session asked for
                                                   (SETUP.EXE's /C): here it waits outside DOS and the BIOS, as the
                                                   stub does at its NEXT, which can't come while its program runs */
        if (dos_vm_next_for(c, ran, base + B_REGS, c->xfer_seg, c->xfer_paras))
            return 3;
    } else if (own_call(c, ran, base))
        return 3;
    if (c->clear == 1) {
        c->clear = 2;
        return 4;
    }
    if (c->exec == 1) {
        put(h, base + B_PATH, c->path, 80);
        i = (u32)strlen(c->tail);
        wr8(h, base + B_TAIL, c->longtail ? 127 : i);   /* (127: the whole line is in CMDLINE, psp.c passes it on) */
        put(h, base + B_TAIL + 1, c->tail, i);
        wr8(h, base + B_TAIL + 1 + i, 13);
        wr8(h, base + B_ENV, 0);
        wr8(h, base + B_ENV + 1, 0);
        if (c->env && c->longtail && !(c->env_seg && c->env_len + 1 <= (u32)c->env_paras * 16))
            kprintf("GLOS-WARN command-cmdline psp=%04x why=no-room env=%u room=%u\n", c->psp, c->env_len,
                    (u32)c->env_paras * 16);    /* (its CMDLINE not passed: the program sees 126 characters) */
        if (c->env && c->env_seg && c->env_len + 1 <= (u32)c->env_paras * 16) {
            put(h, (u32)c->env_seg * 16, c->env, c->env_len);
            wr8(h, (u32)c->env_seg * 16 + c->env_len, 0);
            wr8(h, base + B_ENV, c->env_seg & 0xFF);
            wr8(h, base + B_ENV + 1, c->env_seg >> 8);
        }
        c->exec = 2;
        return 1;
    }
    if (c->ended && !owes(c)) {
        shsess_ended(c->sess, &code);
        wr8(h, base + B_CODE, (u32)code);
        kprintf("GLOS-COMMAND end psp=%04x code=%d\n", c->psp, code);
        drop(c);
        return 0;
    }
    return 2;
}

/* The invalid opcode at tf (V86 code, host h's) is a COMMAND.COM's call: 1, answered; 0: not one. */
int cmdcom_call_in(const struct cmdhost *h, struct trapframe *tf)
{
    u32 at = ((u32)(tf->cs & 0xFFFF) << 4) + (tf->eip & 0xFFFF);
    struct cmdcom *c;
    if (rd8(h, at) != 0x63 || rd8(h, at + 1) != 0xC0 || rd8(h, at + 2) != 'G' || rd8(h, at + 3) != 'C'
        || rd8(h, at + 4) != 'M' || rd8(h, at + 5) != 'D')
        return 0;
    tf->eip = (tf->eip + 6) & 0xFFFF;
    switch (tf->eax & 0xFFFF) {
    case 1:
        tf->eax = (u32)begin(h, tf);
        return 1;
    case 2:
        if (!(c = top_for(h, h->psp(h->ctx)))) {      /* (none of ours: it leaves) */
            tf->eax = 0;
            return 1;
        }
        tf->eax = next(c, tf->ebx);
        return 1;
    }
    tf->eax = 0xFFFF;
    return 1;
}

int cmdcom_call(struct trapframe *tf) { return cmdcom_call_in(&sys_host, tf); }

/* A HLT in V86 code at this segment is a COMMAND.COM's wait: 1 if it has something to do already. */
int cmdcom_waits(u16 cs)
{
    struct cmdcom *c = top(&sys_host);
    return c && c->psp == cs;
}

static int pending(const struct cmdhost *h)
{
    struct cmdcom *c = top(h);
    return c && (c->exec == 1 || c->clear == 1 || owes(c) || c->ended);
}

int cmdcom_pending(void) { return pending(&sys_host); }

/* (N6g.3) A machine's: its COMMAND.COM on top has something to do (its HLT doesn't wait); the machine has ended
   (its COMMAND.COMs, their sessions and what they owed, with it). */
int cmdcom_host_pending(const struct cmdhost *h) { return h->at && pending(h); }

void cmdcom_host_gone(const struct cmdhost *h)
{
    struct cmdcom *t;
    u32 f = irq_save();
    while ((t = top(h)) != 0) {
        kprintf("GLOS-COMMAND gone psp=%04x machine\n", t->psp);
        drop(t);
    }
    irq_restore(f);
}

/* The program the VM runs was killed: a batch file the COMMAND.COM on top was running is not gone on with. */
void cmdcom_killed(void)
{
    struct cmdcom *c = top(&sys_host);
    if (c && c->sess)
        shsess_cmd_stop(c->sess);
}

/* GLOS's own COMMAND.COM for the programs GLOS starts: its path (in GLOS's folder, beside GLOS.CFG), or 0:
   COMSPEC's is theirs (there is none of GLOS's there, or [shell] command = dos). */
const char *cmdcom_path(void)
{
    static char p[96];
    char v[8], *slash;
    if (!(vm.bi->flags & BI_F_OWNCMD))
        return 0;
    v[0] = 0;
    if (kcfg_loaded())
        kcfg_get("shell", "command", v, sizeof v);
    if (!strcmp(v, "dos"))
        return 0;
    if (!p[0]) {
        strncpy(p, vm.bi->cfg_path, sizeof p - 16);
        slash = strrchr(p, '\\');
        strcpy(slash ? slash + 1 : p, "COMMAND.COM");
    }
    return p;
}

/* ---- the session's side (its thread) */

/* Its COMMAND.COM is to start this program, with these variables as its environment: 0, or -1. */
int cmdcom_exec(void *via, struct shsess *sess, const char *path, const char *tail, char *const *vars, int nvars)
{
    struct cmdcom *c = via;
    u32 len = 0, f;
    int i;
    char *env;
    u32 tl = (u32)strlen(tail);
    int lng = tl > 126;                 /* (a batch file's long line, PilotIslands' ~200 characters on p4cuda,
                                           2026-12-10: "GLOS can't run it here" before; now as MS-DOS 7 has it) */
    if (strlen(path) >= sizeof c->path || tl > 1000)
        return -1;
    for (i = 0; i < nvars; i++)
        if (!lng || strncmp(vars[i], "CMDLINE=", 8))    /* (a CMDLINE of its own: the long line's in its place) */
            len += (u32)strlen(vars[i]) + 1;
    if (lng)
        len += 8 + (u32)strlen(path) + tl + 1;
    if (!(env = kmalloc(len + 1)))
        return -1;
    for (i = 0, len = 0; i < nvars; i++) {
        if (lng && !strncmp(vars[i], "CMDLINE=", 8))
            continue;
        strcpy(env + len, vars[i]);
        len += (u32)strlen(vars[i]) + 1;
    }
    if (lng) {                          /* (the program's path first, then the tail as it is: agent.c long_line) */
        u32 pl = (u32)strlen(path);
        memcpy(env + len, "CMDLINE=", 8);
        memcpy(env + len + 8, path, pl);
        memcpy(env + len + 8 + pl, tail, tl);
        env[len + 8 + pl + tl] = 0;
        len += 8 + pl + tl + 1;
    }
    f = irq_save();
    if (c->sess != sess || c->exec) {           /* (its COMMAND.COM has gone) */
        irq_restore(f);
        kfree(env);
        return -1;
    }
    if (c->env)
        kfree(c->env);
    c->env = env;
    c->env_len = len;
    strcpy(c->path, path);
    memcpy(c->tail, tail, lng ? 126 : tl);       /* (a long one: its first 126 characters, the rest in CMDLINE) */
    c->tail[lng ? 126 : tl] = 0;
    c->longtail = (u8)lng;
    c->exec = 1;
    c->host->wake(c->host->ctx);
    irq_restore(f);
    return 0;
}

/* CLS: its COMMAND.COM is to clear the screen (by the BIOS, as the DOS's own does); 0, or -1 (it has gone).
   cmdcom_cleared() says when it has. */
int cmdcom_clear(void *via, struct shsess *sess)
{
    struct cmdcom *c = via;
    u32 f = irq_save();
    int ok = c->sess == sess;
    if (ok) {
        c->clear = 1;
        c->host->wake(c->host->ctx);
    }
    irq_restore(f);
    return ok ? 0 : -1;
}

int cmdcom_cleared(void *via, struct shsess *sess)
{
    struct cmdcom *c = via;
    return c->sess != sess || !c->clear;
}

/* Its program has ended: 1 with its exit code (1 if DOS could not start it), once. */
int cmdcom_done(void *via, struct shsess *sess, int *code)
{
    struct cmdcom *c = via;
    u32 f = irq_save();
    int yes = c->sess == sess && c->exec == 3;
    if (yes) {
        *code = c->result & 0x10000 ? 1 : (int)(c->result & 0xFF);
        c->exec = 0;
    }
    irq_restore(f);
    return yes;
}
