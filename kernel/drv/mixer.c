/* GLOS's mixer (PRD §10.5; docs/milestones-m8.md step E): the apps' streams
 * of sound into the card: a Sound Blaster 16 (sb16.c), found at the start
 * from BLASTER, or else a Crystal CS423x's codec (crystal.c), which GLOS sets
 * up once GLOS.CFG has been read ([sound] crystal; docs/crystal-audio.md).
 *
 * A stream is a ring of signed 16-bit samples in pages shared with its app
 * (struct glos_audio_ring, include/glos/api.h): the app writes, the mixer reads,
 * each moving its own count. The card plays 16-bit stereo at the mixer's
 * rate ([sound] rate, 22050 by default) from two halves of a period each
 * (256 frames); at the end of each half its interrupt has the mixer fill that
 * half again, from every stream at once: the stream's rate converted with a
 * step in 16.16 fixed point (linear between neighbouring samples), mono
 * doubled, its volume applied, the sum clipped. All in integers, in the
 * interrupt: a period's worth is little work, and refilling never waits for
 * an app to run.
 *
 * A stream begins with its first samples. A period in which a stream that has
 * begun has fewer samples than the period needs is an underrun: what there is
 * is played, then silence. GLOS counts both in the stream's header, where the
 * app (SDL's GLOS driver) reads them.
 *
 * While a session runs the card is the session's (session.c): the mixer stops
 * it and starts it again after; the apps are paused meanwhile, and their
 * streams with them. Unless the session's own program has a stream (API 2.5:
 * a full-screen program may open one, api2sess.c): then the mixer keeps the
 * card, or takes it back, and plays that program's streams while it has one
 * (the owner, 2026-11-19: our own games' sound on every card GLOS drives,
 * whatever the graphics card). */
#include <string.h>

#include "dev.h"
#include "devlist.h"
#include "display.h"
#include "kapi.h"
#include "glos/bootinfo.h"
#include "app.h"
#include "arch.h"
#include "dpmi.h"
#include "io.h"
#include "kcfg.h"
#include "kprintf.h"
#include "midi.h"
#include "kmod.h"
#include "mixer.h"
#include "glos/api.h"
#include "ndm.h"
#include "mixgain.h"
#include "mm.h"
#include "pci.h"
#include "pmc.h"
#include "sched.h"
#include "timer.h"
#include "vsbdev.h"
#include "cdrom.h"

#define STREAMS   8
#define PERIOD    256                           /* frames */
#define HEADER    64                            /* the ring's offset in the stream's pages */

static struct strm {
    struct app *a;                              /* 0: free */
    u32 id;
    struct glos_audio_ring *h;                      /* the kernel's view (its pages: mm_win_alloc) */
    u32 pages;
    u8 *ring;
    u32 step, frac;                             /* 16.16: stream frames a mixer frame */
    u8 begun, frame_bytes;
    u32 lin;                                    /* where its app has it */
    u32 short_run, bursts;                      /* underruns in a row now; bursts logged */
    u32 held;                                   /* periods held while GLOS changed its app's mode (display_app_waits) */
    /* API 2.0's (AUDIO's OUT and MIXER) */
    s16 balance;                                /* -256 all left to 256 all right */
    u8 mute, paused;
    u8 want;                                    /* it has fallen below its threshold: its app is to be told, once */
    u16 level[2];                               /* its peaks in the period played last, as it went into the sum */
    u32 threshold;                              /* bytes queued below which its app wants to know (0: it doesn't) */
} st[STREAMS];

static struct {
    u8 on;                                      /* the card found and the mixer wanted */
    u8 out;                                     /* a session has the card */
    u8 found;                                   /* the card is there (sb16_init, crystal_init) */
    u8 desk;                                    /* the desktop wants it playing (mixer_desktop) */
    const struct bootinfo *bi;
    const struct sound_card *card;
    u32 rate, next_id, periods;
    s32 acc[PERIOD * 2];
    u32 master;                                 /* the master's gain, 0 to MIX_UNITY ([sound] volume) ... */
    u8 mute;                                    /* ... and its mute ([sound] mute) */
    u16 level[2];                               /* the output's peaks in the period played last */
} mx;
static u32 kicks;                               /* the card run by hand (mixer_tick) */

static void fill(s16 *out, u32 frames, const struct trapframe *tf);

/* Streams in (API 2.0's AUDIO IN): what the card records, into each one's ring at its own rate and shape. The
   ring is a stream out's the other way round: the mixer writes and moves `write`, the app reads and moves
   `read`. One with no room loses what came (counted in its header's `underruns`). */
#define IN_STREAMS 4
static struct instrm {
    struct app *a;                              /* 0: free */
    u32 id;
    struct glos_audio_ring *h;
    u32 pages;
    u8 *ring;
    u32 step, frac;                             /* 16.16: recorded frames a stream frame */
    u8 frame_bytes, want;
    u32 lin, threshold;
    u16 level[2];
} in[IN_STREAMS];
static u8 recording;                            /* the card is recording */
static u16 in_level[2];                         /* what was recorded last: its peaks */

static void got(const s16 *smp, u32 frames);
static void rec_update(void);

int mixer_init(const struct bootinfo *bi)
{
    mx.rate = bi->sound_rate ? bi->sound_rate : 22050;
    mx.next_id = 1;
    mx.master = MIX_UNITY;
    mx.out = 1;                                 /* (until the desktop is up) */
    mx.bi = bi;
    if (bi->sound_flags & BI_SOUND_OFF)
        return -1;
    if (bi->sb_port && dev_turned_off("sb16")) {       /* ([devices] off: the Sound Blaster is DOS's) */
        sb16_left(bi);
        return -1;
    }
    if (sb16_init(bi) != 0)
        return -1;
    mx.card = &sb16_card;
    mx.found = mx.on = 1;
    return 0;
}

/* GLOS.CFG read (config.c): with no SB16, a Crystal chip set up ([sound] crystal), even with the mixer off, so
   that programs find its SB Pro; the mixer plays through its codec when it is on. */
static void late(void);
void mixer_late(void)
{
    late();
    midi_late();                                /* (a Crystal chip's FM chip and MPU-401: midi.c) */
    vsbdev_init(mx.bi);                         /* the virtual Sound Blaster, where the mixer has a card (vsbdev.c) */
}

/* (K4) A loadable driver's card, its start's claim (kernel/drv/snd_kmod.c). */
void mixer_card_set(const struct sound_card *c) { mx.card = c; }

void mixer_card_leave(void)
{
    if (mx.card && mx.card->leave)
        mx.card->leave();
}
u16 mixer_card_fm(void) { return mx.card && mx.card->fm ? mx.card->fm() : 0; }
u16 mixer_card_fm_legacy(void) { return mx.card && mx.card->fm_legacy ? mx.card->fm_legacy() : 0; }
u16 mixer_card_mpu(void) { return mx.card && mx.card->mpu ? mx.card->mpu() : 0; }
u16 mixer_card_mpu_legacy(void) { return mx.card && mx.card->mpu_legacy ? mx.card->mpu_legacy() : 0; }
u16 mixer_card_sb(void) { return mx.card && mx.card->sb ? mx.card->sb() : 0; }
const char *mixer_card_blaster(void) { return mx.card && mx.card->blaster ? mx.card->blaster() : 0; }

static void late(void)
{
    if (mx.card) {
        kmod_sound_done();
        return;
    }
    kmod_wait_read(30000);                      /* (the loadable drivers' pack: kmod's thread reads it at the start;
                                                   30 s: a 486 reads and unpacks it from a floppy in more than 5,
                                                   2026-12-30, K5c's gate) */
    /* The loadable cards (docs/v1/loadable-drivers-plan.md K4), in the order the chain had them: OPTi's 82C929 and
       the Crystal chips first (one module: opti.c works its codec through crystal.c; [sound] crystal read there),
       then BLASTER's ESS AudioDrive (built in: ess.c, its PnP look below too), then the PCI cards: the CMI8738, the
       ES1371 family, Intel's ICH AC'97, VIA's 686 and 8233, High Definition Audio (snd_kmod.c's, each its card set
       by mixer_card_set) */
    if (kmod_probe_range(KMOD_SOUND, 1, 1) == 0 && mx.card)
        ;
    else if (ess_init(mx.bi) == 0)              /* (phase H: BLASTER's card an ESS AudioDrive, a Sound Blaster Pro
                                                   to sb16.c: ess.c) */
        mx.card = &ess_card;
    else if (kmod_probe_range(KMOD_SOUND, 2, 255) == 0 && mx.card)
        ;
    /* Last, on a PC with no BLASTER and none of the above: the ISA Plug and Play cards are looked for (pnpbus.c:
       the only place a scan of them is made by itself), for an AudioDrive, then a Sound Blaster 16 or ALS100. */
    else if (!mx.bi->sb_port && ess_init_pnp() == 0)
        mx.card = &ess_card;
    else if (!mx.bi->sb_port && sb16_init_pnp() == 0)
        mx.card = &sb16_card;
    /* ... and last of all (no DOS to set BLASTER), a jumpered Sound Blaster 16 where one can be */
    else if (!mx.bi->sb_port && sb16_init_legacy() == 0)
        mx.card = &sb16_card;
    kmod_sound_done();
    if (!mx.card)
        return;
    if (mx.bi->sound_flags & BI_SOUND_OFF)
        return;
    mx.found = mx.on = 1;
    if (mx.desk)
        mixer_desktop(1);
}

/* A PCI sound card's interrupt line, by docs/devices.md's rule (step D1): GLOS takes a line only if every other
   function on it is quiet. A line has one handler: a sound driver that took one shared with the network card
   would take the network's interrupts away with it (the four PCI drivers of phase H took theirs unasked until
   2026-11-24; bench G's shares IRQ 12 with a USB controller, a quiet one). 0, or -1 with the refusal said and
   listed. (The driver claims the card, pci_claim, once it has found it whole.) */
int mixer_pci_line(struct pci_dev *pd, const char *name, const char *tag)
{
    char with[16], why[32], w[8];
    if (dev_take_line(pd, with, sizeof with) != 0) {
        kprintf("GLOS-%s refused shared-irq irq=%u with=%s\n", tag, pd->irq, with);
        ksnprintf(why, sizeof why, "shared-irq:%s", with);
        dev_note(pci_where(pd, w), name, DEVS_REFUSED, why, 0);
        return -1;
    }
    return 0;
}

static int listed_off_sb16(void) { return dev_turned_off("sb16"); }

/* [sound] mixer changed (M9): the card found now if it wasn't looked for, and played if the desktop has it. */
void mixer_enable(int on)
{
    if (on && !mx.on) {
        if (!mx.found && !mx.card) {
            if (listed_off_sb16() || sb16_init(mx.bi) != 0)
                return;
            mx.card = &sb16_card;
        }
        mx.found = mx.on = 1;
        kprintf("GLOS-AUDIO mixer on\n");
        if (mx.desk)
            mixer_desktop(1);
    } else if (!on && mx.on) {
        mx.card->stop();
        mx.out = 1;
        mx.on = 0;
        kprintf("GLOS-AUDIO mixer off\n");
    }
}

/* [sound] rate changed (M9): the card started again at the new rate, every stream's step made anew. */
void mixer_set_rate(u32 rate)
{
    u32 i, f, playing = mx.card && mx.card->running();
    if (rate < 4000 || rate > 48000 || rate == mx.rate)
        return;
    if (recording && mx.card->rec_stop) {
        mx.card->rec_stop();
        recording = 0;
    }
    if (playing)
        mx.card->stop();
    f = irq_save();
    mx.rate = rate;
    for (i = 0; i < STREAMS; i++)
        if (st[i].a) {
            st[i].step = (st[i].h->rate << 16) / rate;
            st[i].h->mixer_rate = rate;
        }
    for (i = 0; i < IN_STREAMS; i++)
        if (in[i].a) {
            in[i].step = (rate << 16) / in[i].h->rate;
            in[i].h->mixer_rate = rate;
        }
    irq_restore(f);
    kprintf("GLOS-AUDIO rate=%u\n", rate);
    if (playing && mx.card->start(mx.rate, PERIOD, fill) != 0)
        mx.on = 0;
    rec_update();
}

int mixer_on(void) { return mx.on && !mx.out; }
int mixer_found(void) { return mx.on; }

/* One stream's samples for the period, added into mx.acc. tf: what the
   card's interrupt broke into; an underrun while it was the stream's own app
   running its code says where in it (the first few of each burst: where a
   program keeps its sound waiting). */
static void take(struct strm *s, u32 frames, const struct trapframe *tf)
{
    struct glos_audio_ring *h = s->h;
    u32 have = (h->write - h->read) / s->frame_bytes, need, i, mask = h->bytes - 1, gl, gr;
    u32 pos = h->read, frac = s->frac, pl = 0, pr = 0;
    s->level[0] = s->level[1] = 0;
    if (s->paused)
        return;                                 /* (what it has waits; no period of its own goes by) */
    if (display_app_waits(s->a)) {              /* GLOS is setting its app's mode for it (a BIOS's mode set on the
                                                   VM's thread: on 86Box's G450 the BIOS clears 32 MB a 64 KB bank at
                                                   a time, ~8 s, gate 69's PrBoom underruns, 2026-11-27): the app
                                                   waits on GLOS and can't feed it, so it is held as if paused */
        s->held++;
        return;
    }
    mix_gains(h->volume, s->balance, s->mute, &gl, &gr);
    if (!s->begun) {
        if (!have)
            return;
        s->begun = 1;
    }
    need = (u32)(((unsigned long long)frames * s->step + frac + 0xFFFF) >> 16) + 1;       /* (the last one's neighbour) */
    h->periods++;
    if (have < need) {
        h->underruns++;
        if (tf && s->short_run < 6 && s->bursts < 16) {
            if ((tf->cs & 3) == 3 && app_cur() == s->a)
                kprintf("GLOS-AUDIO stall stream=%u eip=%x\n", s->id, tf->eip);
            else                                /* (the app waits: for whom) */
                kprintf("GLOS-AUDIO stall stream=%u in=%s%s eip=%x\n", s->id, current->name,
                        (tf->eflags & 0x20000) ? ":v86" : (tf->cs & 3) ? ":user" : "", tf->eip);
        }
        s->short_run++;
    } else if (s->short_run) {                  /* a burst of them over: when, and how long (the first 16) */
        if (s->bursts++ < 16)
            kprintf("GLOS-AUDIO short stream=%u periods=%u t=%u\n", s->id, s->short_run, timer_ticks());
        s->short_run = 0;
    }
    for (i = 0; i < frames; i++) {
        u32 at = frac >> 16, f = (frac & 0xFFFF) >> 1;  /* (fifteen bits of the way between two samples: sixteen,
                                                           times a whole swing from one to the next, overflowed
                                                           thirty-two bits: found in the virtual Sound Blaster's
                                                           copy of this, 2026-11-19) */
        s32 l, r;
        if (at + 1 >= have)
            break;                              /* (the rest silence) */
        if (s->frame_bytes == 2) {
            s16 a = *(s16 *)(s->ring + ((pos + at * 2) & mask)), b = *(s16 *)(s->ring + ((pos + at * 2 + 2) & mask));
            l = r = a + (((b - a) * (s32)f) >> 15);
        } else {
            u32 p = pos + at * 4;
            s16 al = *(s16 *)(s->ring + (p & mask)), ar = *(s16 *)(s->ring + ((p + 2) & mask));
            s16 bl = *(s16 *)(s->ring + ((p + 4) & mask)), br = *(s16 *)(s->ring + ((p + 6) & mask));
            l = al + (((bl - al) * (s32)f) >> 15);
            r = ar + (((br - ar) * (s32)f) >> 15);
        }
        l = (l * (s32)gl) >> 8;
        r = (r * (s32)gr) >> 8;
        mx.acc[i * 2] += l;
        mx.acc[i * 2 + 1] += r;
        if ((u32)(l < 0 ? -l : l) > pl)
            pl = (u32)(l < 0 ? -l : l);
        if ((u32)(r < 0 ? -r : r) > pr)
            pr = (u32)(r < 0 ? -r : r);
        frac += s->step;
    }
    s->level[0] = (u16)(pl > 32767 ? 32767 : pl);
    s->level[1] = (u16)(pr > 32767 ? 32767 : pr);
    i = frac >> 16;                             /* frames used up */
    if (i > have)
        i = have;
    h->read = pos + i * s->frame_bytes;
    s->frac = frac & 0xFFFF;
    if (s->threshold && h->write - h->read < s->threshold)
        s->want |= 1;                           /* (told from the app's tick: mixer_wants) */
    else
        s->want = 0;
}

/* The card's interrupt: a half to fill (16-bit stereo). */
static void fill(s16 *out, u32 frames, const struct trapframe *tf)
{
    u32 i;
    memset(mx.acc, 0, frames * 2 * sizeof mx.acc[0]);
    {
        int paused = apps_paused();             /* (paused apps' streams wait with them; a full-screen program's
                                                   own are what plays then) */
        for (i = 0; i < STREAMS; i++)
            if (st[i].a && (!paused || app_is_session(st[i].a)))
                take(&st[i], frames, tf);
    }
    vsbdev_mix(mx.acc, frames, mx.rate);        /* what a DOS program plays on the virtual Sound Blaster */
    ndm_mix(mx.acc, frames, mx.rate);           /* ... and the native machines on theirs (N6b) */
    cdaudio_mix(mx.acc, frames, mx.rate);       /* a CD's audio, read digitally (cdrom.c, N4's C6) */
    PROF(PS_SOFTFM, midi_mix(mx.acc, frames, mx.rate));        /* ... and soft FM, with no FM chip (midi.c, SF2:
                                                   glos pmc prof's slot softfm is its time) */
    {
        u16 peak[2] = { 0, 0 };
        mix_master(mx.acc, out, frames, mx.master, mx.mute, peak);
        mx.level[0] = peak[0], mx.level[1] = peak[1];
    }
    mx.periods++;
}

static int session_streams(void)        /* streams of a program that is not an app (API 2.5) */
{
    u32 i;
    int n = 0;
    for (i = 0; i < STREAMS; i++)
        n += st[i].a && app_is_session(st[i].a);
    return n;
}

/* The card plays while the desktop has the screen, or a full-screen program has a stream of its own; otherwise
   a session (or no desktop) has the card. With the virtual Sound Blaster on, the real one stays the mixer's: what
   a session's program finds is the virtual card, which the real one plays while it plays (and for 2 s after:
   idle, the real card is stopped but still the mixer's; running it all the time cost a busy program 0.4% on
   bench A, P1, 2026-12-04). But for a session in direct mode, whose ports are not trapped: its program reaches
   the real card, which is the session's as it ever was (vsbdev_on() says no for as long). GLOS-AUDIO out and
   back say when the card goes to a session and comes back (a driver's own stop line is said for an idle stop
   too). Soft FM that sounds keeps the card too (midi_soft_busy, SF3: a session's AdLib music, no desktop). */
static void card_want(void)
{
    static u32 idle_said;
    if (!mx.on)
        return;
    if (mx.desk || session_streams() || vsbdev_wants_card() || ndm_sb_on() || cdaudio_on() || midi_soft_busy()) {
        if (mx.out)
            kprintf("GLOS-AUDIO back card=%s\n", mx.card->name);
        mx.out = 0;
        if (!mx.card->running() && mx.card->start(mx.rate, PERIOD, fill) != 0)
            mx.on = 0;
    } else if (vsbdev_on()) {                   /* the virtual card idle: the real one still the mixer's, stopped */
        if (mx.out)
            kprintf("GLOS-AUDIO back card=%s\n", mx.card->name);
        mx.out = 0;
        if (mx.card->running()) {
            if (idle_said++ < 4)
                kprintf("GLOS-AUDIO idle card=%s\n", mx.card->name);
            mx.card->stop();
        }
    } else {
        if (recording && mx.card->rec_stop)
            mx.card->rec_stop();                /* (a session's from here: both ways) */
        recording = 0;
        mx.card->stop();
        if (!mx.out)
            kprintf("GLOS-AUDIO out card=%s\n", mx.card->name);
        mx.out = 1;
    }
    rec_update();
}

void mixer_refresh(void) { card_want(); }      /* (the virtual Sound Blaster has come on) */

/* BLASTER for the programs GLOS starts: the virtual card's, or else a Crystal chip's own; 0: none of GLOS's. */
const char *mixer_blaster(void) { return vsbdev_blaster() ? vsbdev_blaster() : mixer_card_blaster(); }

/* The mixer is the desktop's: it plays while the desktop has the screen. */
void mixer_desktop(int on)
{
    mx.desk = (u8)(on != 0);
    midi_desktop(on);                           /* (the MIDI ports, with or without a mixer) */
    card_want();
}

/* The card records while the mixer plays and a stream in is open. */
static void rec_update(void)
{
    u32 i, n = 0;
    for (i = 0; i < IN_STREAMS; i++)
        n += in[i].a != 0;
    if (!mx.card || !mx.card->rec_start)
        return;
    if (n && !recording && mx.on && !mx.out && mx.card->running()) {
        if (mx.card->rec_start(mx.rate, PERIOD, got) == 0)
            recording = 1;
    } else if (recording && (!n || mx.out || !mx.on)) {
        mx.card->rec_stop();
        recording = 0;
        in_level[0] = in_level[1] = 0;
    }
}

/* A half recorded (the card's interrupt): into every stream in. */
static void got(const s16 *smp, u32 frames)
{
    u32 i, k, pl = 0, pr = 0;
    for (k = 0; k < frames; k++) {
        u32 l = (u32)(smp[k * 2] < 0 ? -smp[k * 2] : smp[k * 2]), r = (u32)(smp[k * 2 + 1] < 0 ? -smp[k * 2 + 1] : smp[k * 2 + 1]);
        if (l > pl)
            pl = l;
        if (r > pr)
            pr = r;
    }
    in_level[0] = (u16)(pl > 32767 ? 32767 : pl);
    in_level[1] = (u16)(pr > 32767 ? 32767 : pr);
    for (i = 0; i < IN_STREAMS; i++) {
        struct instrm *s = &in[i];
        struct glos_audio_ring *h = s->h;
        u32 frac, mask, w;
        if (!s->a)
            continue;
        s->level[0] = in_level[0], s->level[1] = in_level[1];
        frac = s->frac, mask = h->bytes - 1, w = h->write;
        while ((frac >> 16) < frames) {
            u32 at = frac >> 16, f = frac & 0xFFFF, nx = at + 1 < frames ? at + 1 : at;
            s32 l = smp[at * 2] + (((smp[nx * 2] - smp[at * 2]) * (s32)f) >> 16);
            s32 r = smp[at * 2 + 1] + (((smp[nx * 2 + 1] - smp[at * 2 + 1]) * (s32)f) >> 16);
            if (h->bytes - (w - h->read) < s->frame_bytes) {
                h->underruns++;                 /* (no room: the app is behind; what came is lost) */
                break;
            }
            if (s->frame_bytes == 2) {
                *(s16 *)(s->ring + (w & mask)) = (s16)((l + r) / 2);
            } else {
                *(s16 *)(s->ring + (w & mask)) = (s16)l;
                *(s16 *)(s->ring + ((w + 2) & mask)) = (s16)r;
            }
            w += s->frame_bytes;
            frac += s->step;
        }
        if ((frac >> 16) >= frames)
            frac -= frames << 16;
        else
            frac &= 0xFFFF;                     /* (lost: from the next half's start) */
        s->frac = frac;
        h->write = w;
        h->periods++;
        if (s->threshold && w - h->read >= s->threshold)
            s->want |= 1;
        else
            s->want = 0;
    }
}

/* ---- streams (GLOS_FN_AUDIO, on the app's thread) */

int mixer_open(struct app *a, u32 rate, u32 channels, u32 bytes, u32 *id, u32 *lin)
{
    struct strm *s = 0;
    struct glos_audio_ring *h;
    u32 i, f;
    if (!mx.on)
        return GLOS_E_NO_AUDIO;
    if (rate < 4000 || rate > 48000 || (channels != 1 && channels != 2) || bytes < 4096 || bytes > 65536
        || (bytes & (bytes - 1)))
        return GLOS_E_ARGUMENT;
    for (i = 0; i < STREAMS && !s; i++)
        if (!st[i].a)
            s = &st[i];
    if (!s || !(h = mm_win_alloc(HEADER + bytes)))
        return GLOS_E_MEMORY;
    if (win_map(h, HEADER + bytes, lin) != 0) {
        mm_win_free(h, HEADER + bytes);
        return GLOS_E_MEMORY;
    }
    h->size = sizeof *h;
    h->rate = rate;
    h->channels = channels;
    h->bytes = bytes;
    h->mixer_rate = mx.rate;
    h->period_frames = PERIOD;
    h->volume = 256;
    h->ring = HEADER;
    f = irq_save();
    s->h = h;
    s->pages = HEADER + bytes;
    s->ring = (u8 *)h + HEADER;
    s->step = (rate << 16) / mx.rate;          /* (48000 << 16 fits in 32 bits) */
    s->frac = 0;
    s->begun = 0;
    s->frame_bytes = (u8)(channels * 2);
    s->short_run = s->bursts = s->held = 0;
    s->balance = 0;
    s->mute = s->paused = s->want = 0;
    s->level[0] = s->level[1] = 0;
    s->threshold = 0;
    s->id = mx.next_id++;
    s->lin = *lin;
    s->a = a;
    irq_restore(f);
    *id = s->id;
    kprintf("GLOS-AUDIO open app=%u stream=%u rate=%u channels=%u ring=%u%s\n", app_id(a), s->id, rate, channels, bytes,
            app_is_session(a) ? " session=1" : "");
    if (app_is_session(a)) {                    /* (a full-screen program's: the card is the mixer's while it has one) */
        card_want();
        if (!mx.on) {                           /* (the card would not start again: no stream, and said so) */
            mixer_close(a, s->id);
            return GLOS_E_NO_AUDIO;
        }
    }
    return 0;
}

int mixer_records(void) { return mx.on && mx.card && mx.card->rec_start != 0; }

u32 mixer_streams_in(void)
{
    u32 i, n = 0;
    for (i = 0; i < IN_STREAMS; i++)
        n += in[i].a != 0;
    return n;
}

int mixer_open_in(struct app *a, u32 rate, u32 channels, u32 bytes, u32 *id, u32 *lin)
{
    struct instrm *s = 0;
    struct glos_audio_ring *h;
    u32 i, f;
    if (!mixer_records())
        return GLOS_E_NO_AUDIO;
    if (rate < 4000 || rate > 48000 || (channels != 1 && channels != 2) || bytes < 4096 || bytes > 65536
        || (bytes & (bytes - 1)))
        return GLOS_E_ARGUMENT;
    for (i = 0; i < IN_STREAMS && !s; i++)
        if (!in[i].a)
            s = &in[i];
    if (!s || !(h = mm_win_alloc(HEADER + bytes)))
        return GLOS_E_MEMORY;
    if (win_map(h, HEADER + bytes, lin) != 0) {
        mm_win_free(h, HEADER + bytes);
        return GLOS_E_MEMORY;
    }
    h->size = sizeof *h;
    h->rate = rate;
    h->channels = channels;
    h->bytes = bytes;
    h->mixer_rate = mx.rate;
    h->period_frames = PERIOD;
    h->volume = 256;
    h->ring = HEADER;
    f = irq_save();
    s->h = h;
    s->pages = HEADER + bytes;
    s->ring = (u8 *)h + HEADER;
    s->step = (mx.rate << 16) / rate;           /* (recorded frames a stream frame) */
    s->frac = 0;
    s->frame_bytes = (u8)(channels * 2);
    s->want = 0;
    s->threshold = 0;
    s->level[0] = s->level[1] = 0;
    s->id = mx.next_id++;
    s->lin = *lin;
    s->a = a;
    irq_restore(f);
    *id = s->id;
    rec_update();
    kprintf("GLOS-AUDIO open-in app=%u stream=%u rate=%u channels=%u ring=%u recording=%u\n", app_id(a), s->id, rate, channels,
            bytes, recording);
    return 0;
}

static void drop_in(struct instrm *s)
{
    u32 f = irq_save();
    struct glos_audio_ring *h = s->h;
    u32 pages = s->pages;
    kprintf("GLOS-AUDIO close-in app=%u stream=%u halves=%u lost=%u\n", app_id(s->a), s->id, h->periods, h->underruns);
    s->a = 0;
    irq_restore(f);
    mm_win_free(h, pages);
    rec_update();
}

static void drop(struct strm *s)
{
    u32 f = irq_save();
    struct glos_audio_ring *h = s->h;
    u32 pages = s->pages;
    int sess = app_is_session(s->a);
    kprintf("GLOS-AUDIO close app=%u stream=%u periods=%u underruns=%u%s%u held=%u\n", app_id(s->a), s->id, h->periods,
            h->underruns, " short-at-close=", s->short_run, s->held);
    s->a = 0;
    irq_restore(f);
    mm_win_free(h, pages);                      /* (its mapping in the app: undone by the caller, or gone with it) */
    if (sess)                                   /* (a full-screen program's last one: the card is the session's again) */
        card_want();
}

int mixer_close(struct app *a, u32 id)
{
    u32 i;
    for (i = 0; i < STREAMS; i++)
        if (st[i].a == a && st[i].id == id) {
            phys_unmap(st[i].lin);              /* (its own thread: its own address space) */
            drop(&st[i]);
            return 0;
        }
    for (i = 0; i < IN_STREAMS; i++)
        if (in[i].a == a && in[i].id == id) {
            phys_unmap(in[i].lin);
            drop_in(&in[i]);
            return 0;
        }
    return GLOS_E_ARGUMENT;
}

void mixer_app_gone(struct app *a)
{
    u32 i;
    for (i = 0; i < STREAMS; i++)
        if (st[i].a == a)
            drop(&st[i]);
    for (i = 0; i < IN_STREAMS; i++)
        if (in[i].a == a)
            drop_in(&in[i]);
}

u32 mixer_stat(char *buf, u32 max)
{
    u32 n, i;
    if (!mx.on) {
        n = (u32)ksnprintf(buf, max, "audio off\n");
        return n + midi_stat(buf + n, max - n);
    }
    n = (u32)ksnprintf(buf, max, "audio %s rate=%u period=%u periods=%u irqs=%u card=%s errors=%u kicks=%u\n",
                       mx.out ? "idle" : "on", mx.rate, PERIOD, mx.periods, mx.card->irqs(), mx.card->name,
                       mx.card->errors(), kicks);
    for (i = 0; i < STREAMS && n < max; i++)
        if (st[i].a)
            n += (u32)ksnprintf(buf + n, max - n, "stream %u app=%u rate=%u channels=%u periods=%u underruns=%u\n",
                                st[i].id, app_id(st[i].a), st[i].h->rate, st[i].h->channels, st[i].h->periods,
                                st[i].h->underruns);
    if (vsbdev_blaster() && n < max)            /* (the virtual Sound Blaster: where programs find it) */
        n += (u32)ksnprintf(buf + n, max - n, "blaster virtual %s\n", vsbdev_blaster());
    return n + midi_stat(buf + n, n < max ? max - n : 0);
}

/* (2.38, SYS STAT's STREAM_LIST) The streams open as records (at most max): how many there are. peak: the loudest
   channel's level in the period played last (level[], 0 to 32767), as 0 to 255. */
u32 mixer_stream_records(struct glos_sys_stream *r, u32 max)
{
    u32 i, n = 0, f = irq_save();
    for (i = 0; i < STREAMS; i++) {
        struct glos_sys_stream *e = &r[n];
        u32 pk;
        if (!st[i].a)
            continue;
        if (n++ >= max)
            continue;
        memset(e, 0, sizeof *e);
        e->size = sizeof *e;
        e->id = st[i].id;
        e->app = app_id(st[i].a);
        e->machine = app_machine_id(st[i].a);
        e->rate = st[i].h->rate, e->channels = st[i].h->channels;
        e->periods = st[i].h->periods, e->underruns = st[i].h->underruns;
        e->volume = st[i].h->volume;
        pk = st[i].level[0] > st[i].level[1] ? st[i].level[0] : st[i].level[1];
        e->peak = pk >= 32767 ? 255 : pk >> 7;
        e->period_frames = PERIOD;
        e->bits = st[i].frame_bytes ? st[i].frame_bytes * 8u / (st[i].h->channels ? st[i].h->channels : 1) : 16;
        e->queued_frames = st[i].frame_bytes ? (st[i].h->write - st[i].h->read) / st[i].frame_bytes : 0;
    }
    irq_restore(f);
    return n;
}

/* For GLOS_FN_STAT (M9): the rate, the streams open, and their underruns all told. */
void mixer_counts(u32 *rate, u32 *streams, u32 *underruns)
{
    u32 i, f = irq_save();
    *rate = mx.on ? mx.rate : 0;
    *streams = *underruns = 0;
    for (i = 0; i < STREAMS; i++)
        if (st[i].a) {
            (*streams)++;
            *underruns += st[i].h->underruns;
        }
    irq_restore(f);
}

/* ---- API 2.0's AUDIO (kernel/app/api2audio.c): a stream's properties, the master, the streams, levels, the
   chip's channels. a: the app that asks for a stream of its own; NULL: any app's (the Mixer's). */

static struct strm *find(struct app *a, u32 id)
{
    u32 i;
    for (i = 0; i < STREAMS; i++)
        if (st[i].a && st[i].id == id && (!a || st[i].a == a))
            return &st[i];
    return 0;
}

static struct instrm *find_in(struct app *a, u32 id)
{
    u32 i;
    for (i = 0; i < IN_STREAMS; i++)
        if (in[i].a && in[i].id == id && (!a || in[i].a == a))
            return &in[i];
    return 0;
}

int mixer_get(struct app *a, u32 id, int what, s32 *v)
{
    u32 f = irq_save();
    struct strm *s = find(a, id);
    struct instrm *n = s ? 0 : find_in(a, id);
    int r = 0;
    if (n) {                                    /* a stream in: how much it has recorded, what waits, its threshold */
        if (what == MX_POSITION)
            *v = (s32)(n->h->write / n->frame_bytes);
        else if (what == MX_QUEUED)
            *v = (s32)(n->h->write - n->h->read);
        else if (what == MX_THRESHOLD)
            *v = (s32)n->threshold;
        else
            r = -2;
        irq_restore(f);
        return r;
    }
    if (!s) {
        irq_restore(f);
        return -1;
    }
    switch (what) {
    case MX_VOLUME: *v = (s32)s->h->volume; break;
    case MX_BALANCE: *v = s->balance; break;
    case MX_MUTE: *v = s->mute; break;
    case MX_PAUSE: *v = s->paused; break;
    case MX_THRESHOLD: *v = (s32)s->threshold; break;
    case MX_POSITION: *v = (s32)(s->h->read / s->frame_bytes); break;
    case MX_QUEUED: *v = (s32)(s->h->write - s->h->read); break;
    default: r = -1;
    }
    irq_restore(f);
    return r;
}

int mixer_set(struct app *a, u32 id, int what, s32 v)
{
    u32 f = irq_save();
    struct strm *s = find(a, id);
    struct instrm *n = s ? 0 : find_in(a, id);
    int r = 0;
    if (n) {
        if (what == MX_THRESHOLD) {
            n->threshold = v < 0 ? 0 : (u32)v > n->h->bytes ? n->h->bytes : (u32)v;
            n->want = 0;
        } else {
            r = -2;
        }
        irq_restore(f);
        return r;
    }
    if (!s) {
        irq_restore(f);
        return -1;
    }
    switch (what) {
    case MX_VOLUME: s->h->volume = v < 0 ? 0 : v > 256 ? 256 : (u32)v; break;
    case MX_BALANCE: s->balance = (s16)(v < -256 ? -256 : v > 256 ? 256 : v); break;
    case MX_MUTE: s->mute = (u8)(v != 0); break;
    case MX_PAUSE: s->paused = (u8)(v != 0); break;
    case MX_THRESHOLD: s->threshold = v < 0 ? 0 : (u32)v > s->h->bytes ? s->h->bytes : (u32)v; s->want = 0; break;
    default: r = -1;
    }
    irq_restore(f);
    return r;
}

u32 mixer_streams(struct mixer_stream *out, u32 max)
{
    u32 i, n = 0, f = irq_save();
    for (i = 0; i < STREAMS && n < max; i++)
        if (st[i].a) {
            out[n].id = st[i].id;
            out[n].app = app_id(st[i].a);
            out[n].rate = st[i].h->rate;
            out[n].channels = st[i].h->channels;
            out[n].volume = st[i].h->volume;
            out[n].balance = st[i].balance;
            out[n].mute = st[i].mute;
            out[n].paused = st[i].paused;
            out[n].level[0] = st[i].level[0], out[n].level[1] = st[i].level[1];
            n++;
        }
    irq_restore(f);
    return n;
}

void mixer_master_get(u32 *volume, int *mute)
{
    *volume = mx.master;
    *mute = mx.mute;
}

void mixer_master_set(u32 volume, int mute)
{
    mx.master = volume > MIX_UNITY ? MIX_UNITY : volume;
    mx.mute = (u8)(mute != 0);
}

/* The peaks of the period played last: the output's (id 0) or a stream's. 0, or -1: no such stream. */
int mixer_levels(u32 id, u16 *left, u16 *right)
{
    u32 f = irq_save();
    struct strm *s = id ? find(0, id) : 0;
    int playing = mx.on && !mx.out && mx.card && mx.card->running();
    if (id == 0xFFFFFFFFu || (id && !s && find_in(0, id))) {   /* what is recorded (every stream in has the same) */
        *left = recording ? in_level[0] : 0;
        *right = recording ? in_level[1] : 0;
        irq_restore(f);
        return 0;
    }
    if (id && !s) {
        irq_restore(f);
        return -1;
    }
    *left = !playing ? 0 : s ? s->level[0] : mx.level[0];
    *right = !playing ? 0 : s ? s->level[1] : mx.level[1];
    irq_restore(f);
    return 0;
}

/* A stream of a's has fallen below its threshold since its app was last told: 1 and its id (once each time). */
/* The card's watchdog. A PCI card's line that rises while the PIC's request for it is wiped never interrupts
   again: the card waits, high, for an answer, and an edge-triggered PIC sees no new edge. 86Box's keyboard
   controller lowers IRQ 12 at every byte it sends (kbc_at.c's kbc_do_irq), and its BIOS gives IRQ 12 to PCI
   when there is no PS/2 mouse: the CMI8738 and the ES1371 stopped for good, now and then, at a keystroke
   (Loop A, 2026-11-23: the card pending, the PIC's request gone; the handler run by hand set it going again).
   On a real PC the ELCR makes a PCI line level-triggered, but a lost edge must not cost the sound for good: a
   card that has not interrupted for 125 ms while it plays has its handler run by hand (card->kick). The first
   few are said, with both PICs' request, in-service and mask registers; all are counted (glos audio). */
#define KICK_TICKS 128

void mixer_tick(void)
{
    static u32 seen, since;
    u32 n, now = timer_ticks();
    u8 mirr, misr, sirr, sisr;
    if (!(now & 1023) && mx.on && !mx.out && mx.card && mx.card->running() && vsbdev_on() && !vsbdev_wants_card()
        && !ndm_sb_on() && !midi_soft_busy())
        card_want();                            /* (the virtual card idle 2 s: the real one stopped) */
    if (!mx.on || mx.out || !mx.card || !mx.card->kick || !mx.card->running()) {
        since = now;
        return;
    }
    n = mx.card->irqs();
    if (n != seen || now - since < KICK_TICKS) {
        if (n != seen)
            seen = n, since = now;
        return;
    }
    if (kicks++ < 4) {
        outb(0x20, 0x0A); mirr = inb(0x20);
        outb(0x20, 0x0B); misr = inb(0x20);
        outb(0xA0, 0x0A); sirr = inb(0xA0);
        outb(0xA0, 0x0B); sisr = inb(0xA0);
        kprintf("GLOS-AUDIO kick card=%s irqs=%u pic irr=%02x%02x isr=%02x%02x imr=%02x%02x\n", mx.card->name, n,
                sirr, mirr, sisr, misr, inb(0xA1), inb(0x21));
    }
    mx.card->kick();
    since = now;
}

int mixer_wants(struct app *a, u32 *id)
{
    u32 i;
    for (i = 0; i < STREAMS; i++)
        if (st[i].a == a && st[i].want == 1) {
            st[i].want = 3;                     /* (told: not again until it has been above and fallen once more) */
            *id = st[i].id;
            return 1;
        }
    for (i = 0; i < IN_STREAMS; i++)
        if (in[i].a == a && in[i].want == 1) {
            in[i].want = 3;                     /* (a stream in: it has that much to read) */
            *id = in[i].id;
            return 1;
        }
    return 0;
}

const char *mixer_card(void) { return mx.on && mx.card ? mx.card->name : 0; }

/* The chip's own channels (MX_CH_), through the card's driver: only while the mixer has the card. 0, or -1. FM is
   soft FM's own level where port FM is soft FM (SF2: there is no FM chip to set, whatever FM input the card's
   mixer has). */
int mixer_chan(int chan, int set, u8 *left, u8 *right, u8 *mute)
{
    if (!mx.on || mx.out || !mx.card)
        return -1;
    if (chan == MX_CH_FM && midi_fm_level(set, left, right, mute) == 0)
        return 0;
    if (!mx.card->chan)
        return -1;
    return mx.card->chan(chan, set, left, right, mute);
}

int mixer_input(int set, int *input)
{
    if (!mx.on || mx.out || !mx.card || !mx.card->input)
        return -1;
    return mx.card->input(set, input);
}
