/* GLOS's MIDI ports (API 2.0's AUDIO MIDI_OUT and MIDI_IN; docs/v1/phase-b.md step 10).
 *
 * Port FM is the card's FM chip, an OPL3 or an OPL2, at the AdLib's ports (388h) or where a Crystal chip has it:
 * found by its timer (timer 1 at its shortest sets the status's top bits within 80 microseconds), an OPL3 by its
 * status's low bits being 0. GLOS's FM driver (fm.c) plays it. Register writes wait as the chips ask: an OPL2
 * 3.3 microseconds after the address and 23 after the data (reads of the status port, a microsecond or more
 * each on an ISA bus); an OPL3 needs next to nothing.
 *
 * Port MPU is an MPU-401 in UART mode (BLASTER's P, or a Crystal chip's): command FFh resets it (answered FEh,
 * but not from UART mode), 3Fh enters UART mode (answered FEh); the status port's bit 6 clear says a byte may be
 * written, bit 7 clear that one may be read. It is in UART mode only while an app has it and the desktop has the
 * machine: programs find it as it is after power-on.
 *
 * A port out has a queue of messages with their times (midiq.c). Every kernel tick (1024 a second, in the
 * interrupt) plays what is due: the FM chip's at once, at most TICK_MAX a tick; an MPU-401's go as bytes (with
 * the running status) into a ring that each tick empties as far as the UART takes them. What a port in receives
 * is read on the tick too (and in the SB16's interrupt, which the MPU-401 shares), parsed (midiq.c) and kept
 * with its time for the app's events.
 *
 * While a session has the machine the chips are the session's: what waited is dropped, the notes are ended, the
 * FM chip is an OPL2 again and the MPU-401 back in its first mode; the ports stay open and play again after.
 *
 * (SF2, docs/v1/soft-fm-plan.md) With no FM chip found, port FM can be soft FM instead: the soft OPL3 (softopl.c)
 * through the mixer (softfm.c), where [sound] soft_fm allows it and the mixer has a card. fm.c is the same driver
 * either way: its register writes go to the chip's ports (fm_out) or to the soft chip's queue (soft_out).
 *
 * (SF3) DOS programs reach the soft chip as they would a real one: the system VM's 388h-38Bh (trapped while there is
 * soft FM: vdev.c) and its virtual Sound Blaster's FM ports (vsbdev.c) at once, as its programs reach a real chip;
 * a machine's through midi_lend, as the real chip is lent (ndm.c). Their accesses come here (midi_soft_in and
 * midi_soft_out): writes into the same queue and ring, the status from softfm.c's timers counted by the
 * microsecond (now_us). GLOS's own MIDI leaves the chip to a session's program as it leaves a real one (fm_leave,
 * midi_desktop); a session's end, or a machine's, silences what its program left sounding and makes the soft chip
 * an OPL2 again, as the next program expects to find it (softfm_hand_back). */
#include <string.h>

#include "glos/bootinfo.h"
#include "app.h"
#include "arch.h"
#include "fm.h"
#include "io.h"
#include "joy.h"
#include "kcfg.h"
#include "kprintf.h"
#include "power.h"
#include "mixer.h"
#include "mm.h"
#include "nic.h"
#include "midi.h"
#include "sched.h"
#include "softfm.h"
#include "timer.h"
#include "vm.h"

#define TICK_MAX 8
#define TX 256
#define IN 64

static struct {
    u16 fm_port;
    u8 fm;                                      /* 0 none, 2 an OPL2, 3 an OPL3 (soft FM's too) */
    u16 mpu;                                    /* its port, 0 none */
    u8 mpu_sb;                                  /* ... the SB16's: its interrupt is the card's */
    u8 uart;                                    /* it is in UART mode */
    u8 desk;
    struct out {
        struct app *a;
        struct midiq q;
        u32 played, late;                       /* messages played; the longest any was late, in milliseconds */
    } out[MIDI_PORTS];
    struct app *in_app;
    struct midi_parse parse;
    struct midi_msg in[IN];
    u32 in_h, in_n, in_got, in_lost;
    u8 tx[TX];
    u32 tx_h, tx_n;
    u8 tx_status;                               /* the running status as sent */
    u8 lent;                                    /* (N6g.5) 1 << MIDI_FM, 1 << MIDI_MPU: lent to a machine's program
                                                   (midi_lend), the chip its own as a session's program's */
} md;

static struct softfm *soft;                     /* (SF2) port FM is soft FM: its chip, queue and ring (kmalloc'd) */
static struct waitq soft_wq = WAITQ("sound");                    /* ... its renderer's: woken by the mixer and by a write */

static u32 now_ms(void) { return (u32)(((unsigned long long)timer_ticks() * 125) >> 7); }

/* ---- the FM chip */

static void fm_wait(u32 n)
{
    while (n--)
        inb(md.fm_port);
}

static void fm_out(u16 reg, u8 v)
{
    u16 p = (u16)(md.fm_port + ((reg & 0x100) ? 2 : 0));
    outb(p, (u8)reg);
    fm_wait(md.fm == 3 ? 2 : 6);
    outb((u16)(p + 1), v);
    fm_wait(md.fm == 3 ? 2 : 36);
}

/* (SF3) Microseconds, wrapping: the tick's, finer by the TSC where it has been measured (vjoy.c), as the AdLib
   timers' flags need them (timer 1 at its shortest runs out in 80 us). The TSC's count runs from a base that moves
   on every half second; without a TSC, each call within a tick counts 4 us (a trapped port access at least). */
static u32 now_us(void)
{
    static u32 b_us, b_tick, b_tsc, calls, calls_tick;
    u32 t = timer_ticks(), mhz = joy_tsc_mhz(), d;
    if (!mhz) {
        if (t != calls_tick)
            calls_tick = t, calls = 0;
        else if (calls < 240)
            calls++;
        return (u32)(((unsigned long long)t * 15625) >> 4) + calls * 4;
    }
    if (!b_tick || t - b_tick > 512) {
        d = (u32)ktsc() - b_tsc;
        if (b_tick && t - b_tick < 1024) {      /* (the TSC's count still whole: the base moved on by it) */
            b_us += d / mhz;
            b_tsc += d / mhz * mhz;
        } else {
            b_us = (u32)(((unsigned long long)t * 15625) >> 4);
            b_tsc = (u32)ktsc();
        }
        b_tick = t;
    }
    return b_us + ((u32)ktsc() - b_tsc) / mhz;
}

/* (SF2) fm.c's writes for soft FM: into its queue, placed by the tick (softfm.c); the renderer woken if it had
   stopped (the chip quiet). */
static void soft_out(u16 reg, u8 v)
{
    u32 f = irq_save();
    if (softfm_write(soft, reg, v, timer_ticks()))
        thread_wake(&soft_wq);
    irq_restore(f);
}

/* (SF2) Soft FM's renderer: the chip's samples kept ahead of the mixer, out of the card's interrupt. A chunk at a
   time with interrupts off (32 of the chip's samples: about 0.2 ms with one voice on 86Box's Pentium II 350, 0.4
   with eighteen), the tick's and the card's interrupts coming between; asleep when there is nothing to do. Urgent,
   as the CD's audio reader is: the mixer needs its samples within a period. */
static void soft_render(void *arg)
{
    u32 f = irq_save();
    (void)arg;
    for (;;) {
        if (!softfm_render(soft)) {
            thread_block(&soft_wq);
            continue;
        }
        irq_restore(f);
        f = irq_save();
    }
}

/* (SF2) [sound] soft_fm: off, never; on, wherever there is no FM chip; auto (the default), where there is none and
   the CPU can afford the soft chip. PROVISIONAL: "afford" is CPUID's family 6 or later (the Pentium Pro, II and
   III, the Pentium 4, the Athlon and after), not a 486, a Pentium or a K6. The chip costs ~240 ns a sample silent
   and ~740 with 18 voices on a 3 GHz Xeon (SF1), 49,716 samples a second while it sounds, so a slow P6 (a Pentium
   II at 233 MHz) may well pay too much of its time: SF4 puts a floor on CPURATE's rating here, measured on the
   benches (the rating is not known yet when this is decided: cpurate.c's thread measures it after GLOS.CFG). 0, or
   -1 with why not. */
static int soft_wanted(const char **why)
{
    char v[8];
    u32 i;
    strcpy(v, "auto");
    kcfg_get("sound", "soft_fm", v, sizeof v);
    for (i = 0; v[i]; i++)                      /* (a choice in any case, as GLOS.CFG's are) */
        if (v[i] >= 'A' && v[i] <= 'Z')
            v[i] = (char)(v[i] + 32);
    if (!strcmp(v, "off")) {
        *why = "off";
        return -1;
    }
    if (strcmp(v, "on") && vm.bi->cpu_family < 6) {
        *why = "cpu";
        return -1;
    }
    if (!mixer_found()) {                       /* (no card to play it through, or [sound] mixer = off) */
        *why = "no-mixer";
        return -1;
    }
    return 0;
}

static void fm_find(u16 port)
{
    u8 s1, s2;
    u32 f = irq_save();
    md.fm_port = port;
    md.fm = 2;                                  /* (an OPL2's waits, until it is known) */
    fm_out(0x04, 0x60);                         /* the timers reset */
    fm_out(0x04, 0x80);                         /* the interrupt reset */
    s1 = inb(port);
    fm_out(0x02, 0xFF);                         /* timer 1 at its shortest: 80 microseconds */
    fm_out(0x04, 0x21);                         /* started */
    {
        /* Until its flags are up, paced by port 80h (about a microsecond a read on any PC), for 4 ms at most. It
           was 200 reads of the chip's own status port: over 200 microseconds on an ISA card, but a PCI chip's
           port (the CMI8738's FM at its I/O base + 50h) reads several times as fast, and bench B's real chip was
           looked at before its timer had run out (2026-11-23; 86Box's showed it). */
        u32 n;
        for (n = 0, s2 = 0; n < 4000 && (s2 & 0xE0) != 0xC0; n++) {
            inb(0x80);
            s2 = inb(port);
        }
    }
    fm_out(0x04, 0x60);
    fm_out(0x04, 0x80);
    md.fm = (s1 & 0xE0) != 0x00 || (s2 & 0xE0) != 0xC0 ? 0 : (s2 & 0x06) ? 2 : 3;
    irq_restore(f);
    if (md.fm)
        kprintf("GLOS-MIDI fm port=%x chip=opl%u\n", port, md.fm);
    else if (port >= 0x1000)                    /* (a PCI chip's that was looked for and not found: what it said) */
        kprintf("GLOS-MIDI fm none port=%x status=%02x,%02x\n", port, s1, s2);
}

/* ---- the MPU-401 */

/* (Each try is paced by port 80h, about a microsecond: a PCI chip's ports read too fast to count time by.) */
static int mpu_writable(u32 tries)
{
    while (tries--) {
        if (!(inb((u16)(md.mpu + 1)) & 0x40))
            return 1;
        inb(0x80);
    }
    return 0;
}

static int mpu_cmd(u8 cmd, u32 tries)           /* 0: answered */
{
    if (!mpu_writable(tries))
        return -1;
    outb((u16)(md.mpu + 1), cmd);
    while (tries--) {
        if (!(inb((u16)(md.mpu + 1)) & 0x80) && inb(md.mpu) == 0xFE)
            return 0;
        inb(0x80);
    }
    return -1;
}

static void mpu_find(u16 port, int sb)
{
    u32 f;
    int ok;
    u8 st = inb((u16)(port + 1));
    if (st == 0xFF) {                           /* (nothing there) */
        if (port >= 0x1000)
            kprintf("GLOS-MIDI mpu none port=%x status=ff\n", port);
        return;
    }
    f = irq_save();
    md.mpu = port;
    ok = mpu_cmd(0xFF, 20000) == 0 || mpu_cmd(0xFF, 20000) == 0;       /* (no answer from UART mode: once more) */
    if (!ok)
        md.mpu = 0;
    md.mpu_sb = (u8)(ok && sb);
    irq_restore(f);
    if (ok && !sb)                              /* (GLOS's own card's: no session reaches it, as a NIC's ports) */
        vdev_hide(port, 2);
    if (ok)
        kprintf("GLOS-MIDI mpu port=%x%s\n", port, sb ? "" : " hidden");
    else if (port >= 0x1000)
        kprintf("GLOS-MIDI mpu none port=%x status=%02x,%02x\n", port, st, inb((u16)(port + 1)));
}

static int mpu_mode(int uart)                   /* (interrupts off) 0: it is in that mode */
{
    if (uart && !md.uart) {
        if (mpu_cmd(0x3F, 20000) != 0)
            return -1;
        md.uart = 1;
        md.tx_status = 0;
        if (md.mpu_sb)
            sb16_midi(1);
    } else if (!uart && md.uart) {
        mpu_cmd(0xFF, 300);                     /* (unanswered from UART mode; an answer is read all the same) */
        md.uart = 0;
        if (md.mpu_sb)
            sb16_midi(0);
    }
    return 0;
}

static void tx_put(u8 b)
{
    md.tx[(md.tx_h + md.tx_n++) % TX] = b;
}

static void tx_message(const struct midi_msg *m)
{
    if (m->status != md.tx_status)
        tx_put(md.tx_status = m->status);
    tx_put(m->d1);
    if (midi_len(m->status) == 3)
        tx_put(m->d2);
}

static void tx_notes_off(void)                  /* every channel's notes off, and its pedal up: 80 bytes */
{
    u32 ch;
    for (ch = 0; ch < 16; ch++) {
        tx_put((u8)(0xB0 | ch));
        tx_put(123), tx_put(0);
        tx_put(64), tx_put(0);
    }
    md.tx_status = 0;
}

static void tx_pump(u32 most)
{
    while (most-- && md.tx_n && !(inb((u16)(md.mpu + 1)) & 0x40)) {
        outb(md.mpu, md.tx[md.tx_h]);
        md.tx_h = (md.tx_h + 1) % TX;
        md.tx_n--;
    }
}

/* The MPU-401's bytes read, an app's MIDI in kept. GLOS's own card's MPU-401 (a CMI8738's or a Crystal's) is
   always emptied, in its intelligent mode too: its interrupt is on a line of GLOS's alone, a PCI one held high
   while a byte waits, so a byte left there would interrupt again for ever (the P3's resets, 2026-11-26: a
   session's MPU reset command, FFh, then its answer FEh, unread). A Sound Blaster's (mpu_sb) is a session's
   program's too, outside UART mode: its bytes are left for it (its ISA line raises no more edges meanwhile). */
void midi_mpu_drain(void)
{
    struct midi_msg m;
    u32 n, now;
    if (!md.mpu || (!md.uart && md.mpu_sb) || (md.lent & (1u << MIDI_MPU)))
        return;                                 /* (N6g.5: lent, its bytes the machine's program's) */
    now = now_ms();
    for (n = 0; n < 64 && !(inb((u16)(md.mpu + 1)) & 0x80); n++) {
        u8 b = inb(md.mpu);
        if (!md.uart || !md.in_app || !midi_parse(&md.parse, b, &m))
            continue;
        m.time = now;
        md.in_got++;
        if (md.in_n < IN)
            md.in[(md.in_h + md.in_n++) % IN] = m;
        else
            md.in_lost++;
    }
}

/* ---- the ports */

void midi_init(const struct bootinfo *bi)
{
    fm_find(0x388);
    if (bi->sb_mpu)
        mpu_find((u16)bi->sb_mpu, 1);
}

void midi_late(void)
{
    if (!md.fm && mixer_card_fm()) {            /* (the card's FM: a Crystal chip's, a CMI8738's in its own I/O
                                                   space, an older CMI8738's at the legacy address now that the
                                                   driver has turned it on; K4: the claimed card's hooks) */
        fm_find(mixer_card_fm());
        if (!md.fm && mixer_card_fm_legacy())
            fm_find(mixer_card_fm_legacy());
    }
    if (!md.mpu && sb16_legacy()) {             /* (a native boot's jumpered SB16, BLASTER's P unsaid: its MPU-401
                                                   where Creative's are, 330h, then 300h unless a network card is) */
        mpu_find(0x330, 1);
        if (!md.mpu && !(nic0 && nic0->base && nic0->base <= 0x301 && nic0->base + 0x1F >= 0x300))
            mpu_find(0x300, 1);
    }
    if (!md.mpu && mixer_card_mpu()) {          /* (a Crystal chip's MPU-401, a CMI8738's and its legacy one) */
        mpu_find(mixer_card_mpu(), 0);
        if (!md.mpu && mixer_card_mpu_legacy())
            mpu_find(mixer_card_mpu_legacy(), 0);
    }
    if (!md.fm && !soft) {                      /* (SF2) no FM chip anywhere: soft FM, if it may */
        const char *why = "memory";
        u32 i;
        if (soft_wanted(&why) == 0 && (soft = kmalloc(sizeof *soft)) != 0) {
            softfm_init(soft);
            if (!thread_create("softfm", PRIO_URGENT, soft_render, 0)) {
                kfree(soft);
                soft = 0;
                kprintf("GLOS-MIDI fm none soft=thread\n");
                return;
            }
            md.fm = 3;                          /* (an OPL3's 18 voices in stereo, as fm.c drives one) */
            for (i = 0x388; i <= 0x38B; i++)    /* (SF3: the system VM's programs at the AdLib's ports: vdev.c) */
                cpu_io_trap(i, 1);
            kprintf("GLOS-MIDI fm soft\n");
        } else {
            kprintf("GLOS-MIDI fm none soft=%s\n", why);
        }
    }
}

u16 midi_mpu_port(void) { return md.mpu; }   /* (the device list: whose a Plug and Play MPU-401 is) */

static const char *port_name(u32 port) { return port == MIDI_FM ? "fm" : "mpu"; }

int midi_open(struct app *a, u32 port, int in)
{
    u32 f;
    if (port >= MIDI_PORTS || (port == MIDI_FM ? in || !md.fm : !md.mpu))
        return MIDI_E_NONE;
    f = irq_save();
    if (!md.desk) {
        irq_restore(f);
        return MIDI_E_AWAY;
    }
    if (md.lent & (1u << (in ? MIDI_MPU : port))) {     /* (N6g.5: a DOS program in a machine has the chip, as
                                                   a session's would: GLOS_E_NO_AUDIO, the app's to say) */
        irq_restore(f);
        kprintf("GLOS-MIDI refused app=%u port=%s why=machine\n", app_id(a), port_name(port));
        return MIDI_E_AWAY;
    }
    if (in ? md.in_app != 0 : md.out[port].a != 0) {
        irq_restore(f);
        return MIDI_E_BUSY;
    }
    if (port == MIDI_MPU && mpu_mode(1) != 0) {
        irq_restore(f);
        return MIDI_E_NONE;
    }
    if (in) {
        md.in_app = a;
        memset(&md.parse, 0, sizeof md.parse);
        md.in_h = md.in_n = md.in_got = md.in_lost = 0;
    } else {
        md.out[port].a = a;
        md.out[port].played = md.out[port].late = 0;
        midiq_clear(&md.out[port].q);
        if (port == MIDI_FM)
            fm_reset(soft ? soft_out : fm_out, md.fm == 3);
    }
    irq_restore(f);
    kprintf("GLOS-MIDI open app=%u port=%s dir=%s\n", app_id(a), port_name(port), in ? "in" : "out");
    return 0;
}

void midi_close(struct app *a, u32 port, int in)
{
    u32 f, played = 0, late = 0;
    if (port >= MIDI_PORTS)
        return;
    f = irq_save();
    if (in ? port != MIDI_MPU || md.in_app != a : md.out[port].a != a) {
        irq_restore(f);
        return;
    }
    if (in) {
        md.in_app = 0;
        played = md.in_got, late = md.in_lost;
    } else {
        played = md.out[port].played, late = md.out[port].late;
        md.out[port].a = 0;
        midiq_clear(&md.out[port].q);
        if (port == MIDI_FM) {
            fm_end();
        } else if (md.uart) {                   /* (the tick sends these, then leaves UART mode) */
            md.tx_h = md.tx_n = 0;
            tx_notes_off();
        }
    }
    irq_restore(f);
    kprintf("GLOS-MIDI close app=%u port=%s dir=%s %s=%u %s=%u\n", app_id(a), port_name(port), in ? "in" : "out",
            in ? "received" : "played", played, in ? "lost" : "late", late);
}

int midi_send(struct app *a, u32 port, const struct midi_msg *m, u32 n, u32 *taken)
{
    u32 i = 0;
    int r = 0;
    *taken = 0;
    if (port >= MIDI_PORTS)
        return MIDI_E_NOT_OPEN;
    while (i < n && r == 0) {                   /* (sixteen at a time: a message put in among others moves them) */
        u32 f = irq_save(), now = now_ms(), k;
        if (md.out[port].a != a) {
            irq_restore(f);
            return MIDI_E_NOT_OPEN;
        }
        for (k = 0; k < 16 && i < n && md.desk; k++, i++)
            if ((r = midiq_put(&md.out[port].q, &m[i], now)) != 0)
                break;
        if (!md.desk)                           /* (a session has the machine: nothing waits) */
            i = n;
        irq_restore(f);
    }
    *taken = i;
    return r == -2 ? MIDI_E_MESSAGE : 0;
}

int midi_raw(struct app *a, u32 port, const u8 *b, u32 n)
{
    u32 f, i;
    if (port != MIDI_MPU)
        return MIDI_E_NOT_OPEN;
    f = irq_save();
    if (md.out[port].a != a) {
        irq_restore(f);
        return MIDI_E_NOT_OPEN;
    }
    if (md.tx_n + n > TX) {
        irq_restore(f);
        return MIDI_E_ROOM;
    }
    for (i = 0; i < n && md.uart; i++)
        tx_put(b[i]);
    md.tx_status = 0;
    irq_restore(f);
    return 0;
}

int midi_flush(struct app *a, u32 port)
{
    u32 f;
    if (port >= MIDI_PORTS)
        return MIDI_E_NOT_OPEN;
    f = irq_save();
    if (md.out[port].a != a) {
        irq_restore(f);
        return MIDI_E_NOT_OPEN;
    }
    midiq_clear(&md.out[port].q);
    if (port == MIDI_FM) {
        fm_silence();
    } else if (md.uart) {
        md.tx_h = md.tx_n = 0;
        tx_notes_off();
    }
    irq_restore(f);
    return 0;
}

u32 midi_queued(u32 port) { return port < MIDI_PORTS ? md.out[port].q.n : 0; }

int midi_in_next(struct app *a, struct midi_msg *m)
{
    if (md.in_app != a || !md.in_n)
        return 0;
    *m = md.in[md.in_h];
    md.in_h = (md.in_h + 1) % IN;
    md.in_n--;
    return 1;
}

void midi_tick(void)
{
    struct midi_msg m;
    struct out *o;
    u32 now, n;
    if (!md.desk || (!md.out[MIDI_FM].a && !md.uart))
        return;
    now = now_ms();
    o = &md.out[MIDI_FM];
    for (n = 0; o->a && n < TICK_MAX && midiq_due(&o->q, now, &m); n++) {
        if (now - m.time > o->late)
            o->late = now - m.time;
        o->played++;
        fm_message(m.status, m.d1, m.d2);
    }
    if (!md.uart)
        return;
    o = &md.out[MIDI_MPU];
    for (n = 0; o->a && n < TICK_MAX && md.tx_n + 3 <= TX && midiq_due(&o->q, now, &m); n++) {
        if (now - m.time > o->late)
            o->late = now - m.time;
        o->played++;
        tx_message(&m);
    }
    tx_pump(8);
    midi_mpu_drain();
    if (!o->a && !md.in_app && !md.tx_n)        /* (closed, its last bytes sent) */
        mpu_mode(0);
}

/* (N6g.5) A machine's program reached the FM chip or the MPU-401 (port: MIDI_FM, MIDI_MPU): 0 if it may have the
   chip itself, as a session's program has it (nobody else's: no app has it open, no other machine borrowed it),
   GLOS's driver leaving it silent as a program expects to find it; -1 if not (there is none, or it is busy). Given
   back by midi_unlend at the machine's end: every FM voice silenced (an app's next open sets the chip up again). */
int midi_lend(u32 port)
{
    u32 f = irq_save();
    int r = -1;

    if ((port == MIDI_FM ? md.fm != 0 : port == MIDI_MPU && md.mpu != 0) && !(md.lent & (1u << port))
        && !md.out[port].a && !(port == MIDI_MPU && md.in_app)) {
        md.lent |= (u8)(1u << port);
        if (port == MIDI_FM)
            fm_leave();                         /* (if GLOS's driver had it: silent, an OPL2's) */
        else if (md.uart)
            mpu_mode(0);
        r = 0;
    }
    irq_restore(f);
    if (r == 0)
        kprintf("GLOS-MIDI lent port=%s\n", port_name(port));
    return r;
}

void midi_unlend(u32 port)
{
    u32 f = irq_save(), k;

    if (port < MIDI_PORTS && (md.lent & (1u << port))) {
        md.lent &= (u8)~(1u << port);
        if (port == MIDI_FM && soft) {          /* (every voice off, and the chip an OPL2 again: softfm_hand_back) */
            if (softfm_hand_back(soft, timer_ticks()))
                thread_wake(&soft_wq);
        } else if (port == MIDI_FM) {           /* (every voice off, as the machine's program may have left them) */
            for (k = 0; k < 9; k++) {
                fm_out((u16)(0xB0 + k), 0);
                if (md.fm == 3)
                    fm_out((u16)(0x1B0 + k), 0);
            }
        }
    }
    irq_restore(f);
}

/* ---- (SF3) soft FM at a DOS program's ports */

int midi_soft_on(void) { return soft != 0; }

/* The chip's port (0-3, as at 388h-38Bh), read or written by a program in the system VM or in a machine that has
   borrowed it. A write that wakes the renderer may need the card started again (no desktop, the virtual Sound
   Blaster idle: card_want keeps it while soft FM sounds, midi_soft_busy). */
u8 midi_soft_in(u32 port)
{
    u32 f;
    u8 v;
    if (!soft)
        return 0xFF;
    f = irq_save();
    v = softfm_port_in(soft, port, now_us());
    irq_restore(f);
    return v;
}

void midi_soft_out(u32 port, u8 v)
{
    u32 f;
    int wake;
    if (!soft)
        return;
    f = irq_save();
    wake = softfm_port_out(soft, port, v, timer_ticks(), now_us());
    if (wake)
        thread_wake(&soft_wq);
    irq_restore(f);
    if (wake)
        mixer_refresh();
}

int midi_soft_busy(void) { return soft && (!soft->asleep || soft->made != soft->used); }

/* A session in the system VM has ended: what its program left sounding on the soft chip silenced, the chip an
   OPL2 again for the next, its timers stopped (unless an app plays port FM now, or a machine has it: theirs). */
void midi_session_end(void)
{
    u32 f;
    if (!soft)
        return;
    f = irq_save();
    if (!md.out[MIDI_FM].a && !(md.lent & (1u << MIDI_FM)) && softfm_hand_back(soft, timer_ticks()))
        thread_wake(&soft_wq);
    irq_restore(f);
}

u16 midi_fm_port(void) { return md.fm && !soft ? md.fm_port : 0; }

/* (SF2) The mixer's period (its card's interrupt): soft FM's samples, rendered ahead, added; its renderer woken when
   the ring has room. */
void midi_mix(s32 *acc, u32 frames, u32 rate)
{
    if (soft && softfm_mix(soft, acc, frames, rate, timer_ticks()))
        thread_wake(&soft_wq);
}

/* (SF2) The Mixer's FM channel where it is soft FM's: its level read, or set (0), or -1 if there is no soft FM. */
int midi_fm_level(int set, u8 *left, u8 *right, u8 *mute)
{
    u32 f;
    if (!soft)
        return -1;
    f = irq_save();
    softfm_level(soft, set, left, right, mute);
    irq_restore(f);
    return 0;
}

void midi_desktop(int on)
{
    u32 f = irq_save(), i;
    if (md.desk == (u8)(on != 0)) {
        irq_restore(f);
        return;
    }
    md.desk = (u8)(on != 0);
    if (on) {
        if (md.out[MIDI_FM].a)
            fm_back();
        if (md.out[MIDI_MPU].a || md.in_app)
            mpu_mode(1);
        irq_restore(f);
        return;
    }
    for (i = 0; i < MIDI_PORTS; i++)
        midiq_clear(&md.out[i].q);
    if (md.out[MIDI_FM].a)
        fm_leave();
    md.in_n = 0;
    md.tx_h = md.tx_n = 0;
    if (md.uart && md.out[MIDI_MPU].a)
        tx_notes_off();
    irq_restore(f);
    while (md.tx_n && mpu_writable(20000)) {    /* (now, not on the tick: the session's program is next. The tick
                                                   leaves these alone: the desktop is away) */
        f = irq_save();
        tx_pump(1);
        irq_restore(f);
    }
    f = irq_save();
    md.tx_h = md.tx_n = 0;
    mpu_mode(0);
    irq_restore(f);
}

void midi_app_gone(struct app *a)
{
    midi_close(a, MIDI_FM, 0);
    midi_close(a, MIDI_MPU, 0);
    midi_close(a, MIDI_MPU, 1);
}

int midi_port(u32 port, const char **name, u32 *outs, u32 *ins)
{
    if (port == MIDI_FM && md.fm) {
        *name = soft ? "soft-opl3" : md.fm == 3 ? "opl3" : "opl2";
        *outs = md.out[MIDI_FM].a != 0;
        *ins = 0xFFFFFFFFu;
        return 0;
    }
    if (port == MIDI_MPU && md.mpu) {
        *name = "mpu401";
        *outs = md.out[MIDI_MPU].a != 0;
        *ins = md.in_app != 0;
        return 0;
    }
    return -1;
}

u32 midi_stat(char *buf, u32 max)
{
    u32 n = 0, i;
    if (!md.fm && !md.mpu)
        return 0;
    n = (u32)ksnprintf(buf, max, "midi");
    if (soft)
        n += (u32)ksnprintf(buf + n, max - n, " fm=soft");
    else if (md.fm)
        n += (u32)ksnprintf(buf + n, max - n, " fm=opl%u@%x", md.fm, md.fm_port);
    if (md.mpu)
        n += (u32)ksnprintf(buf + n, max - n, " mpu=%x%s", md.mpu, md.uart ? " uart" : "");
    n += (u32)ksnprintf(buf + n, max - n, "\n");
    for (i = 0; i < MIDI_PORTS && n < max; i++)
        if (md.out[i].a)
            n += (u32)ksnprintf(buf + n, max - n, "midi out port=%s app=%u queued=%u played=%u late=%u voices=%u\n",
                                port_name(i), app_id(md.out[i].a), md.out[i].q.n, md.out[i].played, md.out[i].late,
                                i == MIDI_FM ? fm_sounding() : 0);
    if (md.in_app && n < max)
        n += (u32)ksnprintf(buf + n, max - n, "midi in port=mpu app=%u received=%u lost=%u\n", app_id(md.in_app),
                            md.in_got, md.in_lost);
    if (soft && n < max) {                      /* (SF2: the soft chip's samples made, the mixer's periods with
                                                   them and asleep, writes made early and late, periods the ring ran
                                                   dry in, its level) */
        u32 f = irq_save(), c[10];
        c[0] = soft->made, c[1] = soft->periods, c[2] = soft->slept, c[3] = soft->early, c[4] = soft->late;
        c[5] = soft->short_periods, c[6] = soft->left, c[7] = soft->right, c[8] = soft->mute, c[9] = soft->asleep;
        irq_restore(f);
        n += (u32)ksnprintf(buf + n, max - n, "midi soft samples=%u periods=%u slept=%u early=%u late=%u short=%u "
                            "level=%u,%u%s%s\n", c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8] ? " muted" : "",
                            c[9] ? " asleep" : "");
    }
    return n;
}
