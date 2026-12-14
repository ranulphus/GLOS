/* The CPU's and the board's temperatures (hwmon.h; the owner's "Temps first, then ACPI", 2026-12-13): what can be
 * read is found once as GLOS starts and logged (GLOS-HWMON), and read only when asked (`glos temp`, `glos stat`,
 * the Devices page): no thread polls it. The chips' registers and what they mean are hwmchip.c's (its host test
 * has the data sheets' values); here are the ways to them, in order of safety:
 *
 * 1. The CPU's own, which needs no probing. Intel's IA32_THERM_STATUS (MSR 19Ch), read only where CPUID 1 says the
 *    CPU has it (EDX bit 22), and through try_rdmsr all the same (a #GP is a failed read, never a panic): degrees
 *    below TjMax where CPUID 06h says there is a digital readout (a Core and later), else the thermal monitor's
 *    state alone (a Pentium 4, a Pentium M). AMD's family 0Fh, revisions F and G: the northbridge's function 3 at
 *    00:18.3 (1022:1103), F3xE4. A dual core's sensors are chosen by F3xE4's select bits, written a byte at a time
 *    (pci_write8: the register's bit 31 trips the CPU off if a 1 is written there) and put back as found.
 * 2. The board's monitor over the SMBus: the host controller of an Intel PIIX4 (its function 3), an Intel ICH
 *    (class 0C05h), or a VIA VT82C596/686/8231/8233/8235/8237, used only if the BIOS left it on (GLOS never turns
 *    it on). Every transfer is a byte read ("read byte data": the register's index, then the byte), at 2Ch-2Fh and
 *    4Ch-4Dh only, and at a Winbond's LM75-like sub-addresses (48h-4Fh) only once that Winbond named them; no quick
 *    commands, no writes to a device. An ICH's INUSE_STS semaphore is taken for each batch, and a controller found
 *    busy is left to whoever has it.
 * 3. A Super-I/O's monitor (Winbond W83627 family, ITE IT87): only where the south bridge is known to send ports
 *    2Eh and 4Eh to the LPC bus (an ICH's LPC_EN says so, bits 12 and 13; VIA's LPC bridges send what nothing else
 *    claims there), and not on a laptop's mobile ICH (an embedded controller's ports may be there). The chip's key
 *    is written to the index port, its IDs read (20h, 21h); one that matches no chip known is given AAh
 *    (Winbond's and SMSC's way out; an index write to the rest) and nothing else. One that
 *    matches: its monitor's logical device selected (07h, put back after), its activation (30h) and base (60h,
 *    61h) read, and out (Winbond AAh; ITE 02h to register 02h). A monitor the BIOS left off stays off. Then its
 *    vendor ID read through base+5 and base+6 before anything else; a Winbond's banks 1 and 2 are chosen (4Eh) for
 *    a moment and set back. No port GLOS hasn't found this way is touched: no blind ISA probing (290h).
 *
 * [devices] off = hwmon leaves the board's monitors alone (nothing looked for); a chip's own name there, that
 * chip. */
#include <string.h>

#include "arch.h"
#include "devlist.h"
#include "hwmchip.h"
#include "hwmon.h"
#include "io.h"
#include "kprintf.h"
#include "pci.h"
#include "vm.h"
#include "glos/bootinfo.h"

#define BOARDS 4

/* ---- the CPU */

static struct {
    struct hwm_cpuid id;
    struct hwm_cpu_plan p;
    u32 sig;                            /* CPUID 1's EAX */
    u32 tjmax;                          /* (DTS) the TjMax used */
    u8 tj_msr;                          /* ... 1 if MSR 1A2h's, 0 assumed by the model */
    signed char tm1;                           /* (TM, DTS) MSR 1A0h's bit 3: 1 on, 0 off, -1 not read */
} cpu;

static void cpuid(u32 leaf, u32 r[4])
{
    __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(leaf), "c"(0));
}

static int msr(u32 n, u32 *lo)
{
    u32 v[2], f = irq_save(), r = try_rdmsr(n, v);
    irq_restore(f);
    if (r)
        return -1;
    *lo = v[0];
    return 0;
}

static void cpu_identify(struct hwm_cpuid *id)
{
    u32 r[4], fam, mod;
    memset(id, 0, sizeof *id);
    if (!vm.bi || !vm.bi->cpuid_edx)
        return;
    id->has = 1;
    cpuid(0, r);
    id->max = r[0] < 0x100 ? r[0] : 1;
    id->vendor = r[1] == 0x756E6547u && r[3] == 0x49656E69u && r[2] == 0x6C65746Eu ? HWV_INTEL      /* GenuineIntel */
               : r[1] == 0x68747541u && r[3] == 0x69746E65u && r[2] == 0x444D4163u ? HWV_AMD        /* AuthenticAMD */
               : HWV_OTHER;
    cpuid(1, r);
    cpu.sig = r[0];
    fam = (r[0] >> 8) & 15, mod = (r[0] >> 4) & 15;
    id->stepping = r[0] & 15;
    id->family = fam == 15 ? fam + ((r[0] >> 20) & 0xFF) : fam;
    id->model = fam == 15 || (fam == 6 && id->vendor == HWV_INTEL) ? mod | ((r[0] >> 12) & 0xF0) : mod;
    id->edx1 = r[3], id->ecx1 = r[2];
    if (id->max >= 6) {
        cpuid(6, r);
        id->eax6 = r[0];
    }
    cpuid(0x80000000u, r);              /* (a CPU without the extended leaves answers with a basic one's: checked) */
    if (r[0] >= 0x80000001u && r[0] < 0x80000100u) {
        id->max_ext = r[0];
        if (id->max_ext >= 0x80000007u) {
            cpuid(0x80000007u, r);
            id->edx_8007 = r[3];
        }
        if (id->max_ext >= 0x80000008u) {
            cpuid(0x80000008u, r);
            id->ecx_8008 = r[2];
        }
    }
}

#define K8_F3 0, 0x18, 3                /* the northbridge's miscellaneous control (AMD's family 0Fh) */

/* Core n's F3xE4 (its sensor 0's, on a dual core: the select bits written; the caller puts them back). */
static u32 k8_read(u32 core, u32 found)
{
    if (cpu.p.cores > 1) {
        pci_write8(K8_F3, 0xE4, (u8)hwm_k8_select(found, core));
        return pci_read32(K8_F3, 0xE4);
    }
    return found;
}

static void cpu_find(void)
{
    u32 lo;
    cpu_identify(&cpu.id);
    hwm_cpu_plan(&cpu.id, &cpu.p);
    cpu.tm1 = -1;
    if (cpu.p.kind == HWC_K8 && pci_read32(K8_F3, 0) != 0x11031022u) {
        cpu.p.kind = HWC_NONE;
        cpu.p.why = "no northbridge function 3 at 00:18.3";
    }
    if (cpu.p.kind == HWC_DTS || cpu.p.kind == HWC_TM) {
        if (msr(0x19C, &lo) != 0) {
            cpu.p.kind = HWC_NONE;
            cpu.p.why = "MSR 19Ch not readable";
        } else if (cpu.p.misc_enable && msr(0x1A0, &lo) == 0) {
            cpu.tm1 = (signed char)((lo >> 3) & 1);
        }
    }
    if (cpu.p.kind == HWC_DTS) {
        cpu.tjmax = cpu.p.tjmax, cpu.tj_msr = 0;
        if (!cpu.tjmax) {
            cpu.tjmax = 100;
            if (msr(0x1A2, &lo) == 0 && hwm_tjmax_target(lo))
                cpu.tjmax = hwm_tjmax_target(lo), cpu.tj_msr = 1;
        }
    }
    kprintf("GLOS-HWMON cpu=\"%s\" signature=%08x readout=%s%s%s\n", cpu.p.name, cpu.sig,
            cpu.p.kind == HWC_DTS ? "dts" : cpu.p.kind == HWC_K8 ? "k8" : cpu.p.kind == HWC_TM ? "tm" : "none",
            cpu.p.kind == HWC_NONE ? " why=" : "", cpu.p.kind == HWC_NONE ? cpu.p.why : "");
}

/* ---- the SMBus */

#define HST_STS   0
#define HST_CNT   2
#define HST_CMD   3
#define HST_ADD   4
#define HST_D0    5
#define ST_BUSY   0x01
#define ST_INTR   0x02
#define ST_DEVERR 0x04
#define ST_BUSERR 0x08
#define ST_FAILED 0x10
#define ST_INUSE  0x40                  /* (an ICH's semaphore: a read takes it, a 1 written gives it back) */
#define ST_DONE   (ST_INTR | ST_DEVERR | ST_BUSERR | ST_FAILED)
#define CNT_KILL  0x02
#define CNT_BYTE_DATA 0x08              /* SMB_CMD (bits 4:2) 010: a byte, after the command (the register) */
#define CNT_START 0x40
#define POLLS     200000u               /* status reads at most (about a microsecond each): a transfer takes 0.5-3 ms */

static struct {
    u16 io;
    u8 ich, on, timeouts;
    const char *name;                   /* "piix4", "ich7", "vt8237a" */
    const char *why;                    /* (not on) why not */
    char where[8];
} smb;

static const struct {
    u16 vendor, device;
    u8 base;                            /* the register its I/O base is in */
    const char *name;
} smb_ids[] = {
    /* Intel's PIIX4 (82371AB/EB/MB) function 3 and the 440MX's: SMBBA 90h, SMBHSTCFG D2h bit 0 */
    { 0x8086, 0x7113, 0x90, "piix4" }, { 0x8086, 0x719B, 0x90, "440mx" },
    /* VIA's: 90h on the VT82C596/596B/686 (function 3 or 4) and VT8231 (function 4), D0h on the VT8233 and later
       (function 0, the LPC bridge); the host's configuration D2h bit 0 */
    { 0x1106, 0x3050, 0x90, "vt82c596" }, { 0x1106, 0x3051, 0x90, "vt82c596b" }, { 0x1106, 0x3057, 0x90, "vt82c686" },
    { 0x1106, 0x8235, 0x90, "vt8231" }, { 0x1106, 0x3074, 0xD0, "vt8233" }, { 0x1106, 0x3147, 0xD0, "vt8233a" },
    { 0x1106, 0x3109, 0xD0, "vt8233c" }, { 0x1106, 0x3177, 0xD0, "vt8235" }, { 0x1106, 0x3227, 0xD0, "vt8237" },
    { 0x1106, 0x3337, 0xD0, "vt8237a" }, { 0x1106, 0x3372, 0xD0, "vt8237s" }, { 0x1106, 0x3287, 0xD0, "vt8251" },
};

static u32 cfg8(const struct pci_dev *d, u32 reg)
{
    return (pci_read32(d->bus, d->dev, d->fn, reg & ~3u) >> (8 * (reg & 3))) & 0xFF;
}

static const char *ich_name(u16 device)
{
    switch (device) {
    case 0x2413: return "ich";
    case 0x2423: return "ich0";
    case 0x2443: return "ich2";
    case 0x2483: return "ich3";
    case 0x24C3: return "ich4";
    case 0x24D3: return "ich5";
    case 0x25A4: return "6300esb";
    case 0x266A: return "ich6";
    case 0x27DA: return "ich7";
    case 0x283E: return "ich8";
    case 0x2930: return "ich9";
    case 0x3A30: case 0x3A60: return "ich10";
    }
    return "ich";
}

/* The SMBus's host controller, if the BIOS left it on. */
static void smb_find(void)
{
    const struct pci_dev *d;
    u32 base = 0, on = 0, k;
    int i;
    smb.why = "no SMBus controller known";
    for (i = 0; (d = pci_at(i)) != 0; i++) {
        const char *name = 0;
        int ich = 0;
        if (d->vendor == 0x8086 && d->class == 0x0C && d->subclass == 0x05) {     /* an ICH's (D31:F3) */
            name = ich_name(d->device), ich = 1;
            base = pci_read32(d->bus, d->dev, d->fn, 0x20);     /* SMB_BASE (BAR 4), bits 15:5 */
            base = (base & 1) ? base & 0xFFE0 : 0;
            on = (pci_read32(d->bus, d->dev, d->fn, 4) & 1) && (cfg8(d, 0x40) & 1);     /* I/O decoded, HOSTC.HST_EN */
        } else {
            for (k = 0; k < ARRAY_SIZE(smb_ids); k++)
                if (d->vendor == smb_ids[k].vendor && d->device == smb_ids[k].device)
                    break;
            if (k == ARRAY_SIZE(smb_ids))
                continue;
            name = smb_ids[k].name;
            base = pci_read32(d->bus, d->dev, d->fn, smb_ids[k].base) & 0xFFFF;
            base = (base & 1) ? base & 0xFFF0 : 0;
            on = cfg8(d, 0xD2) & 1;
            if (d->vendor == 0x8086)            /* (the PIIX4's own I/O enable, its command register's bit 0) */
                on = on && (pci_read32(d->bus, d->dev, d->fn, 4) & 1);
        }
        smb.name = name, smb.ich = (u8)ich;
        pci_where(d, smb.where);
        if (dev_turned_off(smb.where)) {
            smb.why = "[devices] off names it";
        } else if (!base || base >= 0xFFF0) {
            smb.why = "no I/O base set";
        } else if (!on) {
            smb.why = "the BIOS left the host off";
        } else {
            smb.io = (u16)base, smb.on = 1, smb.why = 0;
        }
        kprintf("GLOS-HWMON smbus=%s at=%s io=%04x host=%s%s%s\n", name, smb.where, base, smb.on ? "on" : "off",
                smb.on ? "" : " why=", smb.on ? "" : smb.why);
        return;                         /* (the first one: there is one per south bridge) */
    }
}

/* A batch of transfers begins: 0, or -1 (somebody else's: a transfer under way, or an ICH's semaphore held). */
static int smb_take(void)
{
    u8 st;
    if (!smb.on)
        return -1;
    st = inb((u16)(smb.io + HST_STS));  /* (an ICH's: this read takes the semaphore if it was free) */
    if (smb.ich && (st & ST_INUSE))
        return -1;                      /* (held: not ours to give back) */
    if (st & ST_BUSY) {
        if (smb.ich)
            outb((u16)(smb.io + HST_STS), ST_INUSE);
        return -1;
    }
    return 0;
}

static void smb_give(void)
{
    if (smb.ich)
        outb((u16)(smb.io + HST_STS), ST_INUSE);
}

/* One byte read at an SMBus address (hwm_rd): its register's byte, or -1. */
static int smb_rd(void *ctx, u8 addr, u16 reg)
{
    u16 io = smb.io;
    u32 i;
    u8 st;
    (void)ctx;
    if (!smb.on || (reg >> 8) || !addr)
        return -1;                      /* (no banks over the SMBus: they would need a write) */
    st = inb((u16)(io + HST_STS));
    if (st & ST_BUSY)
        return -1;
    if (st & ST_DONE)
        outb((u16)(io + HST_STS), (u8)(st & ST_DONE));  /* (the last transfer's status cleared) */
    outb((u16)(io + HST_ADD), (u8)(addr << 1 | 1));      /* (the address, and the read bit) */
    outb((u16)(io + HST_CMD), (u8)reg);
    outb((u16)(io + HST_CNT), CNT_START | CNT_BYTE_DATA);   /* (INTREN clear: polled, no interrupt or SMI) */
    for (i = 0; i < POLLS; i++) {
        st = inb((u16)(io + HST_STS));
        if (!(st & ST_BUSY) && (st & ST_DONE))
            break;
    }
    if (i == POLLS) {                   /* (the controller stuck: stopped, and after two, never used again) */
        outb((u16)(io + HST_CNT), CNT_KILL);
        outb((u16)(io + HST_CNT), 0);
        outb((u16)(io + HST_STS), ST_DONE);
        if (++smb.timeouts >= 2) {
            smb.on = 0;
            smb.why = "it stopped answering";
        }
        kprintf("GLOS-HWMON smbus timeout addr=%02x reg=%02x status=%02x\n", addr, reg, st);
        return -1;
    }
    outb((u16)(io + HST_STS), (u8)(st & ST_DONE));
    if ((st & (ST_DEVERR | ST_BUSERR | ST_FAILED)) || !(st & ST_INTR))
        return -1;
    return inb((u16)(io + HST_D0));
}

/* ---- the board's chips */

static struct board {
    const struct hwm_chip *c;
    u8 addr;                            /* its SMBus address; 0: through its own ports */
    u8 sio;                             /* (its own ports) the Super-I/O's index port: 2Eh or 4Eh */
    u16 base;                           /* (its own ports) index at base + 5, data at base + 6 */
} boards[BOARDS];
static u32 nboards;
static u8 board_off;
static const char *sio_why = "not looked for";

/* A Super-I/O monitor's register (hwm_rd, ctx its board): a Winbond's bank chosen for the moment and set back. */
static int isa_rd(void *ctx, u8 addr, u16 reg)
{
    const struct board *b = ctx;
    u16 ix = (u16)(b->base + 5), dt = (u16)(b->base + 6);
    u32 bank = reg >> 8, f;
    u8 v, old = 0;
    if (addr || (bank && b->c->family != HWF_WINBOND) || bank > 2)
        return -1;
    f = irq_save();                     /* (the index and its data together) */
    if (bank) {
        outb(ix, 0x4E);
        old = inb(dt);
        outb(dt, (u8)((old & ~7u) | bank));
    }
    outb(ix, (u8)reg);
    v = inb(dt);
    if (bank) {
        outb(ix, 0x4E);
        outb(dt, old);
    }
    irq_restore(f);
    return v;
}

static void board_add(const struct hwm_chip *c, u8 addr, u8 sio, u16 base)
{
    struct board *b;
    char res[24];
    if (nboards == BOARDS)
        return;
    if (dev_turned_off(c->name)) {
        dev_note(c->name, "hwmon", DEVS_OFF, "", 0);
        return;
    }
    b = &boards[nboards++];
    b->c = c, b->addr = addr, b->sio = sio, b->base = base;
    res[0] = 0;
    if (!addr)
        ksnprintf(res, sizeof res, "io=%04x-%04x", base + 5, base + 6);
    dev_note(c->name, "hwmon", DEVS_ON, "", res);
}

/* The SMBus's monitors: 2Ch-2Fh, then 4Ch-4Dh (an LM90 class's); a line for an address that answered, and one
   for them all (how many answered). */
static void smb_scan(void)
{
    const struct hwm_chip *c;
    const char *why;
    u8 a, subs[2] = { 0, 0 };
    u32 k, answered = 0;
    if (smb_take() != 0) {
        kprintf("GLOS-HWMON smbus busy: left to whoever has it\n");
        return;
    }
    for (a = 0x2C; a <= 0x4D && smb.on; a = a == 0x2F ? 0x4C : a + 1) {
        for (k = 0; k < 2 && subs[k] != a; k++)
            ;
        if (k < 2)                      /* (a Winbond's own sub-address: its temperatures are the Winbond's) */
            continue;
        c = a < 0x4C ? hwm_smbus_chip(smb_rd, 0, a, &why) : hwm_smbus_lm90(smb_rd, 0, a, &why);
        if (c || strcmp(why, "no answer"))
            answered++;
        if (c) {
            kprintf("GLOS-HWMON smbus %02x: %s\n", a, c->name);
            if (c->family == HWF_WINBOND)
                hwm_winbond_subs(c, smb_rd(0, a, 0x4A), subs);
            board_add(c, a, 0, 0);
        } else if (strcmp(why, "no answer")) {
            kprintf("GLOS-HWMON smbus %02x: %s (left alone)\n", a, why);
        }
    }
    smb_give();
    kprintf("GLOS-HWMON smbus scanned=2c-2f,4c-4d answered=%u%s\n", answered, smb.on ? "" : " stopped=1");
}

/* The Super-I/O ports the south bridge sends to the LPC bus: bit 0 2Eh, bit 1 4Eh; 0 and *why if none. */
static u32 lpc_ports(const char **why)
{
    const struct pci_dev *d;
    int i;
    *why = "no LPC bridge known (on an ISA board those ports could be anything's)";
    for (i = 0; (d = pci_at(i)) != 0; i++) {
        if (d->class != 0x06 || d->subclass != 0x01 || d->fn != 0)
            continue;
        if (d->vendor == 0x8086 && d->dev == 0x1F) {
            /* an ICH's LPC bridge (D31:F0): LPC_EN, E6h on the ICH to ICH5 and the 6300ESB, 82h from the ICH6 on;
               bit 12 CNF1_LPC_EN (2Eh-2Fh), bit 13 CNF2_LPC_EN (4Eh-4Fh). Not a laptop's (a mobile ICH's): its
               temperatures are its embedded controller's, and 4Eh is the range Intel gives "a microcontroller",
               whose commands a key's bytes could be. */
            static const u16 mobile[] = { 0x244C, 0x248C, 0x24CC, 0x2641, 0x27B9, 0x27BD, 0x2811, 0x2815, 0x2917,
                                          0x2919 };
            u32 old = (d->device >= 0x2410 && d->device <= 0x24DF) || d->device == 0x25A1, en, got, k;
            for (k = 0; k < ARRAY_SIZE(mobile); k++)
                if (d->device == mobile[k]) {
                    *why = "a mobile ICH (a laptop's: its embedded controller's ports)";
                    return 0;
                }
            en = (pci_read32(d->bus, d->dev, d->fn, old ? 0xE4 : 0x80) >> 16) & 0xFFFF;
            got = ((en >> 12) & 1) | (((en >> 13) & 1) << 1);
            if (!got)
                *why = "the ICH sends neither 2Eh nor 4Eh to the LPC bus";
            return got;
        }
        if (d->vendor == 0x1106 && (d->device == 0x3074 || d->device == 0x3147 || d->device == 0x3109
                                    || d->device == 0x3177 || d->device == 0x3227 || d->device == 0x3337
                                    || d->device == 0x3372 || d->device == 0x3287))
            return 3;                   /* (VIA's LPC bridges: what nothing in the south bridge claims) */
    }
    return 0;
}

/* The Super-I/O at port (2Eh or 4Eh) opened with key: its chip and its monitor's base, or 0 (and nothing of it
   touched past its IDs). */
static const struct hwm_chip *sio_try(u16 port, int key, u16 *base)
{
    const struct hwm_chip *c;
    u8 id20, id21, ldn, act, hi, lo;
    u32 f = irq_save();                 /* (the whole sequence at once: some microseconds) */
    if (key == HWK_WINBOND) {
        outb(port, 0x87);
        outb(port, 0x87);
    } else {
        outb(port, 0x87);
        outb(port, 0x01);
        outb(port, 0x55);
        outb(port, port == 0x2E ? 0x55 : 0xAA);
    }
    outb(port, 0x20);
    id20 = inb((u16)(port + 1));
    outb(port, 0x21);
    id21 = inb((u16)(port + 1));
    c = hwm_sio_chip(key, id20, id21);
    if (!c) {
        outb(port, 0xAA);               /* (Winbond's and SMSC's way out; the index register's value to the rest) */
        irq_restore(f);
        if (id20 != 0xFF)
            kprintf("GLOS-HWMON superio port=%02x key=%s id=%02x%02x: not known (left alone)\n", port,
                    key == HWK_WINBOND ? "winbond" : "ite", id20, id21);
        return 0;
    }
    outb(port, 0x07);
    ldn = inb((u16)(port + 1));
    outb((u16)(port + 1), c->ldn);
    outb(port, 0x30);
    act = inb((u16)(port + 1));
    outb(port, 0x60);
    hi = inb((u16)(port + 1));
    outb(port, 0x61);
    lo = inb((u16)(port + 1));
    outb(port, 0x07);
    outb((u16)(port + 1), ldn);         /* (the logical device as found) */
    if (key == HWK_WINBOND) {
        outb(port, 0xAA);
    } else {
        outb(port, 0x02);
        outb((u16)(port + 1), 0x02);    /* (bit 1: back to waiting for the key; bit 0, a reset, not set) */
    }
    irq_restore(f);
    *base = (u16)(hi << 8 | lo) & ~7u;
    kprintf("GLOS-HWMON superio port=%02x key=%s id=%02x%02x chip=%s ldn=%02x active=%u base=%04x\n", port,
            key == HWK_WINBOND ? "winbond" : "ite", id20, id21, c->name, c->ldn, act & 1, *base);
    if (!(act & 1) || *base < 0x100 || *base > 0xFFF0) {
        kprintf("GLOS-HWMON superio %s: its monitor off or not placed (left so)\n", c->name);
        return 0;
    }
    return c;
}

static void sio_scan(void)
{
    static const u16 ports[2] = { 0x2E, 0x4E };
    u32 got = lpc_ports(&sio_why), k;
    int key;
    if (!got) {
        kprintf("GLOS-HWMON superio=skip why=\"%s\"\n", sio_why);
        return;
    }
    sio_why = "none found";
    for (k = 0; k < 2; k++) {
        if (!(got & (1u << k)))
            continue;
        for (key = HWK_WINBOND; key <= HWK_ITE; key++) {
            u16 base = 0;
            const struct hwm_chip *c = sio_try(ports[k], key, &base);
            struct board b;
            if (!c)
                continue;
            b.c = c, b.addr = 0, b.sio = (u8)ports[k], b.base = base;
            if (!hwm_isa_confirm(c, isa_rd, &b)) {
                kprintf("GLOS-HWMON superio %s: its monitor's vendor ID isn't its maker's (left alone)\n", c->name);
                break;
            }
            if (hwm_it87_typed(c))
                kprintf("GLOS-HWMON superio %s types=%02x\n", c->name, isa_rd(&b, 0, 0x51) & 0xFF);
            board_add(c, 0, (u8)ports[k], base);
            break;                      /* (one chip a port) */
        }
    }
}

void hwmon_start(void)
{
    char found[120];
    u32 n = 0, k;
    cpu_find();
    if (dev_turned_off("hwmon")) {
        board_off = 1;
        dev_note("hwmon", "hwmon", DEVS_OFF, "", 0);
    } else {
        smb_find();
        if (smb.on)
            smb_scan();
        sio_scan();
    }
    found[0] = 0;
    if (cpu.p.kind != HWC_NONE)
        n += ksnprintf(found + n, sizeof found - n, "cpu:%s", cpu.p.kind == HWC_DTS ? "dts" : cpu.p.kind == HWC_K8 ? "k8" : "tm");
    for (k = 0; k < nboards && n < sizeof found; k++) {
        if (boards[k].addr)
            n += ksnprintf(found + n, sizeof found - n, "%s%s@smbus:%02x", n ? "," : "", boards[k].c->name, boards[k].addr);
        else
            n += ksnprintf(found + n, sizeof found - n, "%s%s@lpc:%04x", n ? "," : "", boards[k].c->name, boards[k].base);
    }
    kprintf("GLOS-HWMON found=%s\n", n ? found : "none");
}

/* ---- reading them */

struct out {
    char *b;
    u32 n, room;
};

static void put(struct out *o, const char *fmt, ...)
{
    __builtin_va_list ap;
    if (o->n + 1 >= o->room)
        return;
    __builtin_va_start(ap, fmt);
    o->n += (u32)kvsnprintf(o->b + o->n, o->room - o->n, fmt, ap);
    __builtin_va_end(ap);
    if (o->n >= o->room)
        o->n = o->room - 1;
}

static void put_t(struct out *o, s32 mdeg, const char *after)
{
    char t[16];
    if (mdeg == HWM_NONE) {
        put(o, "-");
    } else {
        hwm_fmt(t, sizeof t, mdeg);
        put(o, "%s%s", t, after);
    }
}

/* A board's temperatures now: how many (0: its SMBus not to be had). */
static u32 board_read(struct board *b, s32 t[HWM_TEMPS])
{
    u32 n;
    t[0] = t[1] = t[2] = HWM_NONE;
    if (!b->addr)
        return hwm_chip_temps(b->c, isa_rd, b, 0, t);
    if (smb_take() != 0)
        return 0;
    n = hwm_chip_temps(b->c, smb_rd, 0, b->addr, t);
    smb_give();
    return n;
}

static void board_where(struct out *o, const struct board *b)
{
    if (b->addr)
        put(o, "SMBus %02xh, %s at %s", b->addr, smb.name, smb.where);
    else
        put(o, "Super-I/O at %02xh, its monitor at %04xh", b->sio, b->base);
}

static void board_line(struct out *o, struct board *b)
{
    s32 t[HWM_TEMPS];
    u32 n = board_read(b, t), k;
    if (!n) {
        put(o, "busy (the SMBus in use by somebody else)");
    } else {
        for (k = 0; k < n; k++) {
            put(o, "%s%s ", k ? ", " : "", b->c->label[k]);
            put_t(o, t[k], t[k] < 0 ? " C (nothing wired?)" : " C");  /* (no PC's board is below 0 C in a room: an
                input set up with no sensor on it, as p4cuda's IT8712F's temp1 -55 and temp2 -2 with 51h 1Ch) */
        }
    }
    put(o, " (%s, ", b->c->full);
    board_where(o, b);
    put(o, ")");
}

static void cpu_lines(struct out *o)
{
    u32 st = 0, k;
    s32 t, tc;
    int valid;
    switch (cpu.p.kind) {
    case HWC_DTS:
        if (msr(0x19C, &st) != 0) {
            put(o, "cpu 0: not read (MSR 19Ch)\n");
            break;
        }
        t = hwm_dts_mdeg(st, cpu.tjmax, &valid);
        put(o, "cpu 0: ");
        if (valid)
            put_t(o, t, " C");
        else
            put(o, "no valid reading");
        put(o, " (%s digital readout, MSR 19Ch; TjMax %u %s", cpu.p.name, cpu.tjmax,
            cpu.tj_msr ? "from MSR 1A2h" : "assumed by the model");
        if (st & 3)
            put(o, "; thermal monitor %s", hwm_tm_state(st));
        put(o, ")\n");
        break;
    case HWC_K8: {
        u32 found = pci_read32(K8_F3, 0xE4);
        for (k = 0; k < cpu.p.cores; k++) {
            u32 e4 = k8_read(k, found);
            t = hwm_k8_mdeg(e4, cpu.p.rev, &tc);
            put(o, "cpu %u: ", k);
            put_t(o, t, " C");
            put(o, " (%s revision %c sensor, F3xE4 CurTmp - 49", cpu.p.name, (char)cpu.p.rev);
            if (tc != t) {
                put(o, "; Tcontrol ");
                put_t(o, tc, " C");
            }
            put(o, ")\n");
        }
        if (cpu.p.cores > 1)            /* (the select bits as they were found) */
            pci_write8(K8_F3, 0xE4, (u8)found);
        break;
    }
    case HWC_TM:
        if (msr(0x19C, &st) != 0) {
            put(o, "cpu: not read (MSR 19Ch)\n");
            break;
        }
        put(o, "cpu: no readout (%s: thermal monitor %s%s)\n", cpu.p.name, hwm_tm_state(st),
            cpu.tm1 == 1 ? ", TM1 on" : cpu.tm1 == 0 ? ", TM1 off" : "");
        break;
    default:
        break;
    }
}

/* Why no board monitor is read: what was looked at. */
static void board_none(struct out *o)
{
    if (board_off) {
        put(o, "[devices] off names hwmon");
        return;
    }
    if (smb.on)
        put(o, "none known on the SMBus (%s at %s)", smb.name, smb.where);
    else if (smb.name)
        put(o, "the SMBus (%s at %s) not used: %s", smb.name, smb.where, smb.why);
    else
        put(o, "no SMBus controller known");
    put(o, "; Super-I/O: %s", sio_why);
}

u32 hwmon_text(char *b, u32 room)
{
    struct out o = { b, 0, room };
    u32 k;
    if (!room)
        return 0;
    b[0] = 0;
    if (cpu.p.kind == HWC_NONE && !nboards) {
        put(&o, "none (cpu: %s, %s; board: ", cpu.p.name, cpu.p.why);
        board_none(&o);
        put(&o, ")\n");
        return o.n;
    }
    if (cpu.p.kind == HWC_NONE)
        put(&o, "cpu: no readout (%s: %s)\n", cpu.p.name, cpu.p.why);
    else
        cpu_lines(&o);
    for (k = 0; k < nboards; k++) {
        put(&o, "board %s: ", boards[k].c->name);
        board_line(&o, &boards[k]);
        put(&o, "\n");
    }
    if (!nboards) {
        put(&o, "board: none (");
        board_none(&o);
        put(&o, ")\n");
    }
    return o.n;
}

u32 hwmon_json(char *b, u32 room)
{
    struct out o = { b, 0, room };
    u32 k, j, n = 0, found;
    s32 t[HWM_TEMPS];
    if (!room)
        return 0;
    b[0] = 0;
    put(&o, "{");
    if (cpu.p.kind == HWC_DTS) {
        u32 st;
        int valid;
        if (msr(0x19C, &st) == 0) {
            s32 m = hwm_dts_mdeg(st, cpu.tjmax, &valid);
            if (valid) {
                put(&o, "\"cpu0\":");
                put_t(&o, m, "");
                n++;
            }
        }
    } else if (cpu.p.kind == HWC_K8) {
        found = pci_read32(K8_F3, 0xE4);
        for (k = 0; k < cpu.p.cores; k++) {
            put(&o, "%s\"cpu%u\":", n++ ? "," : "", k);
            put_t(&o, hwm_k8_mdeg(k8_read(k, found), cpu.p.rev, 0), "");
        }
        if (cpu.p.cores > 1)
            pci_write8(K8_F3, 0xE4, (u8)found);
    }
    for (k = 0; k < nboards; k++) {     /* (a Super-I/O's: microseconds; the SMBus's take milliseconds a byte) */
        if (boards[k].addr)
            continue;
        board_read(&boards[k], t);
        put(&o, "%s\"%s\":[", n++ ? "," : "", boards[k].c->name);
        for (j = 0; j < boards[k].c->ntemp; j++) {
            put(&o, "%s", j ? "," : "");
            if (t[j] == HWM_NONE)
                put(&o, "null");
            else
                put_t(&o, t[j], "");
        }
        put(&o, "]");
    }
    put(&o, "}");
    return o.n;
}

u32 hwmon_detail(const char *id, char *b, u32 room)
{
    struct out o = { b, 0, room };
    u32 k;
    if (!room)
        return 0;
    b[0] = 0;
    for (k = 0; k < nboards; k++)
        if (!strcmp(boards[k].c->name, id)) {
            board_line(&o, &boards[k]);
            put(&o, "\n");
            break;
        }
    return o.n;
}
