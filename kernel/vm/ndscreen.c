/* The screen machine (ndscreen.h; docs/v1/native-dos.md, N6f): who has the PC's card, and the BIOS calls the
 * system VM's thread makes for it. One request at a time (a kmutex), carried out at the stub's NEXT (v86.c's
 * vm_next, beside the desktop's own mode sets and apps' calls) and waited for by the machine's thread. A request
 * not taken in time is given up: the VM thread then finds nothing to do, or does it and nobody reads the answer. */
#include <string.h>

#include "glos/bootinfo.h"
#include "io.h"
#include "display.h"
#include "dpmi.h"
#include "kmutex.h"
#include "kprintf.h"
#include "ndscreen.h"
#include "sched.h"
#include "timer.h"
#include "vm.h"

enum { R_NONE, R_TAKE, R_GIVE, R_INT, R_RUN };

#define WAIT_TICKS (30u * 1024u)                /* (a session may have the system VM a while: then the machine's
                                                   mode set fails, said in the log) */

static struct {
    u32 owner;                                  /* the machine with the screen, 0: none */
    u8 had_desk;                                /* the desktop was up when it took it */
    u8 away;                                    /* (2026-12-18) R_GIVE for a machine switched away from */
    struct kmutex mx;
    volatile u8 kind, done, busy;               /* (busy: the VM thread is making it; it is then waited out) */
    u8 vec, where;
    int result;
    u32 id, len;
    struct rmregs r;
    u8 data[NDS_BIG];                           /* (the call's buffer, here: not the caller's stack, which a
                                                   request given up leaves) */
    u32 buf_at;                                 /* (where it was in the system VM: seg << 16 | off) */
    void (*fn)(void *arg);                      /* (R_RUN's) */
    void *arg;
    struct waitq q;
} s;

/* The request in s, made by the VM thread: its result, or -1 if not made in time. (s.mx held.) */
static int ask(int kind)
{
    u32 f = irq_save(), until = timer_ticks() + WAIT_TICKS;
    int r;

    s.done = 0;
    s.kind = (u8)kind;
    vm_kick();
    while (!s.done)
        if (!thread_wait(waitq_named(&s.q, "screen"), s.busy ? 0 : until) && !s.busy)
            break;
    r = s.done ? s.result : -1;
    if (!s.done)
        s.kind = R_NONE;                        /* (given up: if the VM thread hasn't begun it, it won't) */
    irq_restore(f);
    return r;
}

int nds_take(u32 id)
{
    int r;

    if (s.owner == id)
        return 0;
    if (s.owner)
        return -1;
    kmutex_lock(&s.mx);
    s.id = id;
    r = ask(R_TAKE);
    kmutex_unlock(&s.mx);
    if (r != 0)
        kprintf("GLOS-NDOS screen id=%u refused%s\n", id, r == -1 ? " (no answer)" : "");
    return r == 0 ? 0 : -1;
}

void nds_give(u32 id)
{
    if (!id || s.owner != id)
        return;
    kmutex_lock(&s.mx);
    s.id = id;
    ask(R_GIVE);
    kmutex_unlock(&s.mx);
}

void nds_give_away(u32 id)
{
    if (!id || s.owner != id)
        return;
    kmutex_lock(&s.mx);
    s.id = id;
    s.away = 1;                                 /* (R_GIVE drains a Radeon's CP, not stops it: it comes back) */
    ask(R_GIVE);
    s.away = 0;
    kmutex_unlock(&s.mx);
}

u32 nds_owner(void) { return s.owner; }

int nds_vm_pending(void) { return s.kind != R_NONE; }

int nds_int(u8 vec, struct rmregs *r, int where, u8 *buf, u32 len)
{
    int res;

    if (len > NDS_BIG || (where != NDS_NONE && !buf))
        return -1;
    kmutex_lock(&s.mx);
    s.vec = vec, s.r = *r, s.where = (u8)where, s.len = where != NDS_NONE ? len : 0;
    if (s.len)
        memcpy(s.data, buf, len);
    res = ask(R_INT);
    if (res == 0) {
        *r = s.r;
        if (s.len)
            memcpy(buf, s.data, len);
    }
    kmutex_unlock(&s.mx);
    return res;
}

int nds_run(void (*fn)(void *arg), void *arg)
{
    int res;

    kmutex_lock(&s.mx);
    s.fn = fn, s.arg = arg;
    res = ask(R_RUN);
    kmutex_unlock(&s.mx);
    return res;
}

u32 nds_last_buf(void) { return s.buf_at; }

void nds_bda(u8 *b49, u8 *b84)
{
    u32 k;

    for (k = 0; k < 0x1E; k++)
        b49[k] = vm_rd8(0x449 + k);
    for (k = 0; k < 7; k++)
        b84[k] = vm_rd8(0x484 + k);
}

/* ---- the VM thread's side */

/* INT 21h 48h/49h in the system VM, as the desktop's 4F00h has its block (display.c's bios_modes): the block's
   segment, or 0. */
static u32 dos_block(u32 paras, u32 seg)
{
    struct rmregs r;

    memset(&r, 0, sizeof r);
    r.eax = seg ? 0x4900 : 0x4800, r.ebx = paras, r.es = (u16)seg;
    r.ss = vm.loader_cs, r.sp = (u16)vm.bi->kill_sp, r.flags = 2;
    if (rm_call(0, &r, RM_INT, 0x21, 0, 0) != 0 || (r.flags & FL_CF))
        return 0;
    return seg ? seg : r.eax & 0xFFFF;
}

static int bios_int(void)
{
    u32 off = __builtin_offsetof(struct stub_data, path), seg = vm.loader_cs, block = 0, lin;
    u8 keep[NDS_BUF];
    int r;

    if (s.len > NDS_BUF) {                      /* (a VBE block: in DOS memory of the system VM's) */
        if (!(block = dos_block((s.len + 15) / 16, 0)))
            return -2;
        seg = block, off = 0;
    }
    lin = vm_lin(seg, off);
    if (!block)
        memcpy(keep, vm_ptr(lin), NDS_BUF);     /* (the stub's EXEC buffers, lent as glos shot and the desktop's
                                                   4F01h lend them, and put back) */
    s.buf_at = seg << 16 | off;
    if (s.where != NDS_NONE) {
        memcpy(vm_ptr(lin), s.data, s.len);
        s.r.es = (u16)seg;
        if (s.where == NDS_ESDI)
            s.r.edi = (s.r.edi & 0xFFFF0000u) | off;
        else if (s.where == NDS_ESDX)
            s.r.edx = (s.r.edx & 0xFFFF0000u) | off;
        else
            s.r.ebp = (s.r.ebp & 0xFFFF0000u) | off;
    }
    s.r.ss = vm.loader_cs;                      /* (the stub's own stack, as the desktop's mode sets use) */
    s.r.sp = (u16)vm.bi->kill_sp;
    s.r.flags = 2;
    r = rm_call(0, &s.r, RM_INT, s.vec, 0, 0);
    if (s.where != NDS_NONE)
        memcpy(s.data, vm_ptr(lin), s.len);
    if (block)
        dos_block(0, block);
    else
        memcpy(vm_ptr(lin), keep, NDS_BUF);
    return r == 0 ? 0 : -2;
}

int nds_vm_int(u8 vec, struct rmregs *r)
{
    int res;

    s.vec = vec, s.r = *r, s.where = NDS_NONE, s.len = 0;
    res = bios_int();
    *r = s.r;
    return res == 0 ? 0 : -1;
}

void nds_vm_turn(void)
{
    u32 f = irq_save(), k;
    int r = 0, kind = s.kind;

    if (kind)
        s.busy = 1;
    irq_restore(f);
    if (!kind)
        return;
    switch (kind) {
    case R_TAKE:
        if (display_held()) {                   /* (a session has it: a program in the system VM) */
            r = -2;
            break;
        }
        s.had_desk = display_desktop_bpp() != 0;
        if (s.had_desk)
            display_session(1);                 /* (the desktop down, text mode, the keyboard not the desktop's) */
        /* The DAC's entries 64-255 black, as a PC's after its start: text mode's BIOS call loads only the first
           64, and a VESA BIOS's 256-colour mode set may load fewer than all (the G200's loads 248), so what the
           desktop or the last machine left there would show in a program's picture that uses the BIOS's palette
           (Loop A's ndswitch v-desk, 2026-12-01: the desktop's green ramp in 248-255). */
        outb(0x3C8, 64);
        for (k = 64 * 3; k < 256 * 3; k++)
            outb(0x3C9, 0);
        s.owner = s.id;
        kprintf("GLOS-NDOS screen id=%u taken desk=%u\n", s.id, s.had_desk);
        break;
    case R_GIVE:
        /* The card settled first, as at the system VM's session end (vm/session.c's remode_to): a Radeon's engine
           stopped, the Savage4's reset, the SiS 6326's extended registers the BIOS's again (display.c). A program
           in a machine left them as the system VM's would; without this every machine's end skipped them (DOS-GL's
           unmarked SISTRI in a machine, the P3, 2026-12-11). A card stuck past its resets: no mode set, as there. */
        if ((s.away ? display_card_drain() : display_card_settle()) != 0) {     /* (a machine switched away from:
                                                   its command processor kept for its return, 2026-12-18) */
            kprintf("GLOS-NDOS screen id=%u given back: the card is stuck, no mode set\n", s.owner);
            s.owner = 0;
            break;
        }
        if (s.had_desk) {
            display_session(0);                 /* (the desktop's mode and picture again) */
        } else {
            struct rmregs t;

            memset(&t, 0, sizeof t);
            t.eax = 0x0003;
            s.r = t, s.where = NDS_NONE, s.vec = 0x10;
            bios_int();
            display_card_unblank();             /* (a Permedia 2 its guard blanked: shown again) */
        }
        (void)display_card_dirty();             /* (a mode set made either way here: the desktop's, or mode 3) */
        kprintf("GLOS-NDOS screen id=%u given back\n", s.owner);
        s.owner = 0;
        break;
    case R_INT:
        r = bios_int();
        break;
    case R_RUN:
        s.fn(s.arg);
        break;
    }
    f = irq_save();
    s.result = r;
    s.kind = R_NONE;
    s.busy = 0;
    s.done = 1;
    thread_wake(&s.q);
    irq_restore(f);
}
