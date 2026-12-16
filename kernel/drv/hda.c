/* Intel High Definition Audio (bench H's VIA VT8237A, 1106:3288; any controller of PCI class 0403h: Intel's
 * ICH6 on, NVIDIA's, ATI's, SiS's, VIA's), as a card for GLOS's mixer (mixer.c): playback of 16-bit stereo, its
 * output's volume and mute. The owner, 2026-12-01 (bench H's sound).
 *
 * From Intel's "High Definition Audio Specification" revision 1.0a (2010): the controller's registers in its
 * memory BAR (GCAP 00h, GCTL 08h, STATESTS 0Eh, INTCTL 20h, INTSTS 24h, the immediate command registers
 * 60h-68h, the stream descriptors from 80h, input streams first, 20h each), the verbs a codec takes (section
 * 7.3) and its widgets' parameters. FreeBSD's hdac(4)/hdaa(4) (BSD) for the order of the bring-up; Linux's
 * snd-hda (GPL) as a behaviour reference only.
 *
 * Commands go through the immediate command registers (ICOI/ICII/ICIS), not the CORB and RIRB rings: no DMA for
 * them, so nothing of theirs depends on the controller snooping the CPU's caches. The output is one stream: a
 * buffer of two halves, a two-entry buffer descriptor list with an interrupt at each entry's end, so the mixer
 * fills the half just played (no position register is read: VIA's LPIB is known to be unreliable). The buffer
 * and the list are flushed from the caches after each fill (CLFLUSH where the CPU has it), for a controller that
 * doesn't snoop.
 *
 * The codec's output path: from an output pin (line out first, then the headphones, then a speaker; a jack or a
 * fixed device, never "none"), through mixers and selectors (connection lists), to a DAC (an audio output
 * widget). Every amplifier on it unmuted at 0 dB (an output amplifier's offset), the pin's output enabled (and
 * its headphone amplifier, and EAPD where it has one), the DAC given stream 1, channel 0, and the format.
 *
 * Log: GLOS-HDA found mem=X irq=N id=VVVV:DDDD codecs=M; GLOS-HDA codec N vendor=VVVVDDDD afg=N; GLOS-HDA path
 * pin=N(KIND) dac=N via=...; GLOS-HDA start rate=N frames=N; GLOS-HDA stop irqs=N; refused no-mem|no-irq|
 * no-reset|no-codec|no-path|no-command. */
#include <string.h>
#include "devlist.h"
#include "io.h"
#include "kprintf.h"
#include "mixer.h"
#include "mm.h"
#include "pci.h"
#include "vm.h"

#define GCAP     0x00
#define GCTL     0x08
#define STATESTS 0x0E
#define INTCTL   0x20
#define INTSTS   0x24
#define ICOI     0x60
#define ICII     0x64
#define ICIS     0x68
#define SD_CTL   0x00                   /* (a stream descriptor's: + 80h + 20h x its number) 24 bits */
#define SD_STS   0x03
#define SD_LPIB  0x04
#define SD_CBL   0x08
#define SD_LVI   0x0C
#define SD_FMT   0x12
#define SD_BDPL  0x18
#define SD_BDPU  0x1C

#define CTL_SRST 0x01
#define CTL_RUN  0x02
#define CTL_IOCE 0x04
#define CTL_ERRS 0x18                   /* FIFO error, descriptor error interrupts */
#define STS_BCIS 0x04
#define STS_ALL  0x1C

#define W_OUT    0                      /* widget types (Audio Widget Capabilities 23:20) */
#define W_MIXER  2
#define W_SELECT 3
#define W_PIN    4

#define MAXNODES 64
#define PATH     8

static struct {
    int found, running;
    struct pci_dev *pci;
    volatile u8 *r;                     /* the registers */
    u32 phys;
    u8 irq, claimed, codec, afg, clflush;
    u32 sd;                             /* the output stream's descriptor offset */
    u32 sd_bit;                         /* ... its bit in INTCTL and INTSTS */
    u8 *buf;
    u32 *bdl;
    u32 buf_phys, bdl_phys, frames, half, irqs, errors, bytes;
    mixer_fill fill;
    u8 path[PATH], npath, sel[PATH];    /* the output path: the pin first, the DAC last; each node's chosen input */
    u8 pin, dac;
    u32 out_caps;                       /* the volume's amplifier (Amplifier Capabilities, output): its steps */
    u8 vol_node;                        /* ... the node that has it (0: none) */
    u8 master, mute;                    /* the volume as asked (0 to 255) */
} hd;

static u32 rd32(u32 a) { return *(volatile u32 *)(hd.r + a); }
static u16 rd16(u32 a) { return *(volatile u16 *)(hd.r + a); }
static u8 rd8(u32 a) { return *(volatile u8 *)(hd.r + a); }
static void wr32(u32 a, u32 v) { *(volatile u32 *)(hd.r + a) = v; }
static void wr16(u32 a, u16 v) { *(volatile u16 *)(hd.r + a) = v; }
static void wr8(u32 a, u8 v) { *(volatile u8 *)(hd.r + a) = v; }

static void us(u32 n)
{
    while (n--)
        inb(0x80);
}

/* The CPU's caches written back over [p, p + n): for a controller that reads memory without snooping them. */
static void flush(const void *p, u32 n)
{
    const u8 *a = (const u8 *)((u32)p & ~63u), *e = (const u8 *)p + n;
    if (!hd.clflush)
        return;
    for (; a < e; a += 64)
        __asm__ volatile("clflush (%0)" :: "r"(a) : "memory");
    __asm__ volatile("" ::: "memory");
}

/* ---- the codec, by the immediate command registers */

/* A verb to node `nid`: the codec's answer, or -1 if none came (a millisecond). */
static s32 verb(u32 nid, u32 v, u32 payload)
{
    u32 cmd = (u32)hd.codec << 28 | (nid & 0x7F) << 20 | (v > 0xF ? (v << 8 | (payload & 0xFF)) : (v << 16 | (payload & 0xFFFF)));
    u32 i;
    for (i = 0; i < 1000 && (rd16(ICIS) & 1); i++)
        us(1);
    if (rd16(ICIS) & 1)
        return -1;
    wr16(ICIS, 2);                              /* (an old answer's "valid" cleared) */
    wr32(ICOI, cmd);
    wr16(ICIS, 1);
    for (i = 0; i < 1000 && (rd16(ICIS) & 3) != 2; i++)
        us(1);
    if ((rd16(ICIS) & 3) != 2)
        return -1;
    return (s32)rd32(ICII);
}

static u32 param(u32 nid, u32 p) { s32 r = verb(nid, 0xF00, p); return r < 0 ? 0 : (u32)r; }

/* The node's connection list: up to `max` nids. */
static u32 conns(u32 nid, u8 *out, u32 max)
{
    u32 len = param(nid, 0x0E), n = len & 0x7F, i, k = 0, prev = 0;
    int longf = (len & 0x80) != 0;
    for (i = 0; i < n && k < max; i += longf ? 2 : 4) {
        u32 e = (u32)verb(nid, 0xF02, i), j;
        for (j = 0; j < (longf ? 2u : 4u) && i + j < n && k < max; j++) {
            u32 c = longf ? (e >> (16 * j)) & 0xFFFF : (e >> (8 * j)) & 0xFF;
            u32 nidc = c & (longf ? 0x7FFF : 0x7F);
            if (c & (longf ? 0x8000 : 0x80)) {  /* (a range: prev+1 .. nidc) */
                u32 x;
                for (x = prev + 1; x <= nidc && k < max; x++)
                    out[k++] = (u8)x;
            } else {
                out[k++] = (u8)nidc;
            }
            prev = nidc;
        }
    }
    return k;
}

static u32 wtype(u32 nid) { return (param(nid, 0x09) >> 20) & 0xF; }

/* A path from `nid` to a DAC, depth first (mixers and selectors between): its length, the nodes in hd.path from
   `depth` on. */
static int find_dac(u32 nid, u32 depth)
{
    u8 c[16];
    u32 n, i, t = wtype(nid);
    if (depth >= PATH)
        return 0;
    hd.path[depth] = (u8)nid;
    if (t == W_OUT)
        return (int)depth + 1;
    if (depth && t != W_MIXER && t != W_SELECT)
        return 0;
    n = conns(nid, c, sizeof c);
    for (i = 0; i < n; i++) {
        int len = find_dac(c[i], depth + 1);
        if (len) {
            hd.sel[depth] = (u8)i;
            return len;
        }
    }
    return 0;
}

/* An amplifier set (verb 3h): output (1) or input (0, its index), both channels, unmuted at gain, or muted. */
static void amp(u32 nid, int output, u32 index, u32 gain, int mute)
{
    verb(nid, 0x3, (output ? 0x8000u : 0x4000u) | 0x3000u | (index & 0xF) << 8 | (mute ? 0x80u : 0) | (gain & 0x7F));
}

static u32 amp_0db(u32 caps) { return caps & 0x7F; }  /* (the offset: the step that is 0 dB) */

/* The volume (0 to 255) at the path's output amplifier: 255 at 0 dB, 0 at its least; muted at 0 or when asked. */
static void volume_set(void)
{
    u32 steps, g;
    if (!hd.vol_node)
        return;
    steps = amp_0db(hd.out_caps);               /* (to 0 dB, not past it: no clipping) */
    g = steps * hd.master / 255;
    amp(hd.vol_node, 1, 0, g, hd.mute || !hd.master);
}

/* The codec's audio function group powered, its output path found and set up. 0, or -1. */
static int codec_up(void)
{
    static const u8 order[] = { 0x0, 0x2, 0x1 };       /* line out, headphones, speaker */
    u32 sub = param(0, 0x04), start = (sub >> 16) & 0xFF, n = sub & 0xFF, i, k, o;
    u32 vendor = param(0, 0x00);
    hd.afg = 0;
    for (i = 0; i < n; i++)
        if ((param(start + i, 0x05) & 0xFF) == 0x01)
            hd.afg = (u8)(start + i);
    kprintf("GLOS-HDA codec %u vendor=%08x afg=%u\n", hd.codec, vendor, hd.afg);
    if (!hd.afg)
        return -1;
    verb(hd.afg, 0x7FF, 0);                     /* (the function group reset) */
    us(1000);
    verb(hd.afg, 0x705, 0);                     /* (D0) */
    us(10000);
    sub = param(hd.afg, 0x04), start = (sub >> 16) & 0xFF, n = sub & 0xFF;
    if (n > MAXNODES)
        n = MAXNODES;
    for (k = 0; k < sizeof order && !hd.npath; k++)
        for (i = 0; i < n && !hd.npath; i++) {
            u32 nid = start + i, cfg;
            int len;
            if (wtype(nid) != W_PIN || !(param(nid, 0x0C) & 0x10))     /* (a pin that can output) */
                continue;
            cfg = (u32)verb(nid, 0xF1C, 0);
            if ((cfg >> 30) == 1 || ((cfg >> 20) & 0xF) != order[k])
                continue;                       /* (no connection, or not the kind looked for now) */
            if ((len = find_dac(nid, 0)) > 1) {
                hd.npath = (u8)len;
                hd.pin = (u8)nid, hd.dac = hd.path[len - 1];
            }
        }
    if (!hd.npath)
        return -1;
    for (o = 0; o < hd.npath; o++) {            /* each node on it: its input chosen, its amplifiers open */
        u32 nid = hd.path[o], caps = param(nid, 0x09), oc;
        if (caps & 0x400)                       /* (a widget with power control of its own: D0) */
            verb(nid, 0x705, 0);
        if (o + 1 < hd.npath && wtype(nid) != W_MIXER)
            verb(nid, 0x701, hd.sel[o]);        /* (a pin or a selector: the input the path goes through) */
        if (caps & 0x2) {                       /* (input amplifiers: the path's input unmuted, a mixer's others muted) */
            u32 ic = (caps & 0x8) ? param(nid, 0x0D) : param(hd.afg, 0x0D), j, nc;
            u8 c[16];
            nc = wtype(nid) == W_MIXER ? conns(nid, c, sizeof c) : 1;
            for (j = 0; j < nc; j++)
                amp(nid, 0, wtype(nid) == W_MIXER ? j : (o + 1 < hd.npath ? hd.sel[o] : 0), amp_0db(ic),
                    wtype(nid) == W_MIXER && j != hd.sel[o]);
        }
        if (caps & 0x4) {                       /* (an output amplifier: 0 dB; the volume's, the one nearest the DAC) */
            oc = (caps & 0x8) ? param(nid, 0x12) : param(hd.afg, 0x12);
            amp(nid, 1, 0, amp_0db(oc), 0);
            hd.vol_node = (u8)nid, hd.out_caps = oc;
        }
    }
    verb(hd.pin, 0x707, 0x40u | ((param(hd.pin, 0x0C) & 0x8) ? 0x80u : 0));    /* out (and the headphone amp) */
    if (param(hd.pin, 0x0C) & 0x10000)
        verb(hd.pin, 0x70C, 0x02);              /* EAPD: the external amplifier on */
    verb(hd.dac, 0x706, 0x10);                  /* stream 1, channel 0 */
    {
        char t[64];
        u32 m = 0;
        for (o = 1; o + 1 < hd.npath && m + 6 < sizeof t; o++)
            m += (u32)ksnprintf(t + m, sizeof t - m, "%s%u", m ? "," : "", hd.path[o]);
        t[m] = 0;
        kprintf("GLOS-HDA path pin=%u(%s) dac=%u via=%s\n", hd.pin,
                (((u32)verb(hd.pin, 0xF1C, 0) >> 20) & 0xF) == 2 ? "headphones" : (((u32)verb(hd.pin, 0xF1C, 0) >> 20) & 0xF) == 1
                ? "speaker" : "line", hd.dac, m ? t : "-");
    }
    hd.master = 255;
    return 0;
}

/* ---- the controller */

static int reset(void)
{
    u32 i;
    wr32(GCTL, rd32(GCTL) & ~1u);               /* into reset ... */
    for (i = 0; i < 1000 && (rd32(GCTL) & 1); i++)
        us(10);
    us(100);
    wr32(GCTL, rd32(GCTL) | 1u);                /* ... and out */
    for (i = 0; i < 1000 && !(rd32(GCTL) & 1); i++)
        us(10);
    if (!(rd32(GCTL) & 1))
        return -1;
    us(1000);                                   /* (the codecs say they are there within 521 us) */
    return 0;
}

int hda_init(void)
{
    struct pci_dev *pd = 0;
    char w[8], r[64];
    u32 cmd, i, gcap, iss, codecs;
    s32 id;
    for (i = 0; (pd = pci_at((int)i)) != 0; i++)
        if (pd->class == 0x04 && pd->subclass == 0x03)
            break;
    if (!pd || dev_pci_off(pd, "hda"))
        return -1;
    if ((pd->bar[0] & 1) || !(pd->bar[0] & ~15u) || ((pd->bar[0] & 6) == 4 && pd->bar[1])) {
        kprintf("GLOS-HDA refused no-mem\n");
        dev_note(pci_where(pd, w), "hda", DEVS_REFUSED, "no-mem", 0);
        return -1;
    }
    if (!pd->pin || pd->irq == 0 || pd->irq > 15) {
        kprintf("GLOS-HDA refused no-irq\n");
        dev_note(pci_where(pd, w), "hda", DEVS_REFUSED, "no-irq", 0);
        return -1;
    }
    hd.phys = pd->bar[0] & ~15u;
    if (!(hd.r = mm_dev_map(hd.phys, 0x4000))) {
        kprintf("GLOS-HDA refused no-map\n");
        return -1;
    }
    if (mixer_pci_line(pd, "hda", "HDA") != 0)
        return -1;
    hd.pci = pd;
    hd.irq = pd->irq;
    cmd = pci_read32(pd->bus, pd->dev, pd->fn, 0x04);
    pci_write32(pd->bus, pd->dev, pd->fn, 0x04, (cmd & 0xFFFF) | 0x06);       /* (memory and bus master) */
    {
        u32 a, b, c, d;                         /* CLFLUSH: CPUID 1, EDX bit 19 */
        __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1));
        hd.clflush = (d >> 19) & 1;
    }
    if (reset() != 0) {
        kprintf("GLOS-HDA refused no-reset\n");
        dev_note(pci_where(pd, w), "hda", DEVS_REFUSED, "no-reset", 0);
        return -1;
    }
    gcap = rd16(GCAP);
    iss = (gcap >> 8) & 0xF;
    if (!((gcap >> 12) & 0xF)) {
        kprintf("GLOS-HDA refused no-output-stream gcap=%x\n", gcap);
        return -1;
    }
    hd.sd = 0x80 + 0x20 * iss;                  /* (the first output stream: after the input streams) */
    hd.sd_bit = 1u << iss;
    codecs = rd16(STATESTS) & 0x7FFF;
    kprintf("GLOS-HDA found mem=%x irq=%u id=%04x:%04x rev=%u gcap=%04x codecs=%x clflush=%u\n", hd.phys, hd.irq,
            pd->vendor, pd->device, pd->rev, gcap, codecs, hd.clflush);
    for (i = 0; i < 15 && !hd.npath; i++)       /* (the first codec with an output path: an audio one, not a modem) */
        if (codecs & (1u << i)) {
            hd.codec = (u8)i;
            if ((id = verb(0, 0xF00, 0)) < 0) {
                kprintf("GLOS-HDA refused no-command codec=%u\n", i);
                continue;
            }
            codec_up();
        }
    if (!hd.npath) {
        kprintf("GLOS-HDA refused %s\n", codecs ? "no-path" : "no-codec");
        dev_note(pci_where(pd, w), "hda", DEVS_REFUSED, codecs ? "no-path" : "no-codec", 0);
        return -1;
    }
    wr32(INTCTL, 0);
    hd.found = 1;
    pci_claim(pd);
    ksnprintf(r, sizeof r, "mem=%08x irq=%u codec=%u", hd.phys, hd.irq, hd.codec);
    dev_note(pci_where(pd, w), "hda", DEVS_ON, "", r);
    return 0;
}

/* The stream's format for a rate: 16 bits, two channels; 48 kHz or 44.1 kHz's base, multiplied and divided. 0
   if none is that rate. */
static u16 format(u32 rate)
{
    static const struct { u32 rate; u16 f; } t[] = {
        { 48000, 0x0000 }, { 44100, 0x4000 }, { 32000, 0x0A00 }, { 24000, 0x0100 }, { 22050, 0x4100 },
        { 16000, 0x0200 }, { 11025, 0x4300 }, { 8000, 0x0500 }, { 96000, 0x0800 }, { 88200, 0x4800 } };
    u32 i;
    for (i = 0; i < sizeof t / sizeof t[0]; i++)
        if (t[i].rate == rate)
            return (u16)(t[i].f | 0x0011);       /* (16 bits, two channels) */
    return 0;
}

/* The controller's interrupt: the stream's buffer completions; each a half played, filled again. The line may be
   another device's too (bench H's IRQ 10: SATA, the network card, USB): nothing done if INTSTS has nothing. */
static void irq(struct trapframe *tf)
{
    u32 st = rd32(INTSTS), rounds;
    u8 s;
    if (!(st & 0x80000000u))
        return;
    vm_irq_mine(hd.irq);                        /* (its own: not given to a DOS driver on the line, v86.c) */
    for (rounds = 0; rounds < 4 && ((s = rd8(hd.sd + SD_STS)) & STS_ALL); rounds++) {
        wr8(hd.sd + SD_STS, s & STS_ALL);
        if (s & 0x18)
            hd.errors++;
        if ((s & STS_BCIS) && hd.running) {
            hd.irqs++;
            hd.fill((s16 *)(hd.buf + hd.half * hd.bytes), hd.frames, tf);
            flush(hd.buf + hd.half * hd.bytes, hd.bytes);
            hd.half ^= 1;
        }
    }
}

static void claim(void)
{
    if (!hd.claimed) {
        vm_claim_irq(hd.irq, irq);
        hd.claimed = 1;
    }
}

static void stream_reset(void)
{
    u32 i;
    wr8(hd.sd + SD_CTL, rd8(hd.sd + SD_CTL) & ~(CTL_RUN | CTL_IOCE | CTL_ERRS));
    for (i = 0; i < 1000 && (rd8(hd.sd + SD_CTL) & CTL_RUN); i++)
        us(10);
    wr8(hd.sd + SD_CTL, CTL_SRST);
    for (i = 0; i < 1000 && !(rd8(hd.sd + SD_CTL) & CTL_SRST); i++)
        us(10);
    wr8(hd.sd + SD_CTL, 0);
    for (i = 0; i < 1000 && (rd8(hd.sd + SD_CTL) & CTL_SRST); i++)
        us(10);
    wr8(hd.sd + SD_STS, STS_ALL);
}

static int hda_start(u32 rate, u32 frames, mixer_fill fill)
{
    u16 f = format(rate);
    u32 bytes = frames * 4;
    if (!hd.found || !f || frames < 16 || bytes * 2 > 0x100000) {
        kprintf("GLOS-HDA error=rate-or-size rate=%u frames=%u\n", rate, frames);
        return -1;
    }
    if (!hd.bdl && !(hd.bdl = dma_alloc(1, &hd.bdl_phys)))
        return -1;
    if (!hd.buf || bytes > hd.bytes) {
        if (!(hd.buf = dma_alloc((bytes * 2 + 4095) / 4096, &hd.buf_phys))) {
            kprintf("GLOS-HDA error=dma-buffer\n");
            return -1;
        }
    }
    hd.frames = frames, hd.bytes = bytes, hd.fill = fill, hd.half = 0;
    fill((s16 *)hd.buf, frames, 0);
    fill((s16 *)(hd.buf + bytes), frames, 0);
    flush(hd.buf, bytes * 2);
    memset(hd.bdl, 0, 32);
    hd.bdl[0] = hd.buf_phys, hd.bdl[1] = 0, hd.bdl[2] = bytes, hd.bdl[3] = 1;          /* (IOC) */
    hd.bdl[4] = hd.buf_phys + bytes, hd.bdl[5] = 0, hd.bdl[6] = bytes, hd.bdl[7] = 1;
    flush(hd.bdl, 32);
    claim();
    stream_reset();
    wr32(hd.sd + SD_BDPL, hd.bdl_phys);
    wr32(hd.sd + SD_BDPU, 0);
    wr32(hd.sd + SD_CBL, bytes * 2);
    wr16(hd.sd + SD_LVI, 1);
    wr16(hd.sd + SD_FMT, f);
    verb(hd.dac, 0x2, f);                       /* (the DAC's converter format: the stream's) */
    verb(hd.dac, 0x706, 0x10);
    wr8(hd.sd + SD_CTL + 2, 0x10);              /* stream tag 1 (bits 23:20) */
    wr32(INTCTL, rd32(INTCTL) | 0x80000000u | hd.sd_bit);
    hd.running = 1;
    wr8(hd.sd + SD_CTL, CTL_RUN | CTL_IOCE | CTL_ERRS);
    volume_set();
    kprintf("GLOS-HDA start rate=%u frames=%u buf=%x fmt=%04x\n", rate, frames, hd.buf_phys, f);
    return 0;
}

static void hda_stop(void)
{
    if (!hd.found || !hd.running)
        return;
    stream_reset();
    wr32(INTCTL, rd32(INTCTL) & ~hd.sd_bit);
    hd.running = 0;
    kprintf("GLOS-HDA stop irqs=%u errors=%u lpib=%x\n", hd.irqs, hd.errors, rd32(hd.sd + SD_LPIB));
}

static void hda_kick(void) { irq(0); }
static int hda_running(void) { return hd.running; }
static u32 hda_irqs(void) { return hd.irqs; }
static u32 hda_errors(void) { return hd.errors; }

/* The chip's mixer: the master (the path's output amplifier) alone; wave the same (no other source is mixed). */
static int hda_chan(int chan, int set, u8 *left, u8 *right, u8 *mute)
{
    if (!hd.found || (chan != MX_CH_MASTER && chan != MX_CH_WAVE) || !hd.vol_node)
        return -1;
    if (chan == MX_CH_WAVE) {                   /* (fixed at full: the master is the volume) */
        *left = *right = 255, *mute = 0;
        return 0;
    }
    if (set) {
        hd.master = (u8)(*left > *right ? *left : *right);
        hd.mute = *mute ? 1 : 0;
        volume_set();
    }
    *left = *right = hd.master, *mute = hd.mute;
    return 0;
}

const struct sound_card hda_card = { "hda", hda_start, hda_stop, hda_running, hda_irqs, hda_errors, hda_chan, 0, 0,
                                     0, hda_kick,
                                        hda_leave, 0, 0, 0, 0, 0, 0 };

/* glos exit, and before a reset (a reset by the keyboard controller is the CPU's alone: a bus master left running
   goes on reading and writing memory the next system is loading into, bench H 2026-12-01): the stream stopped,
   the controller held in reset (its DMA engines off). */
void hda_leave(void)
{
    if (!hd.found)
        return;
    stream_reset();
    hd.running = 0;
    wr32(INTCTL, 0);
    wr32(GCTL, rd32(GCTL) & ~1u);
    kprintf("GLOS-HDA left\n");
}
