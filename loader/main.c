/* GLOSLDR.SYS's loader (docs/supervisor.md §2; docs/v1/native-dos.md, native boot). 16-bit real mode, Open Watcom
 * small model, with no DOS under it: GLOS's boot sector loads GLOSLDR.SYS, loader/nprelude.S runs it and
 * nstart.asm calls native_main(). Files by kernel/fs/fat.c over INT 13h, memory from loader/nlib.c. It shows the
 * start-up menu, checks the machine, finds the memory GLOS may use (raw: INT 15h E820h/E801h/88h), reads GLOSK.BIN,
 * builds the first page tables and enters the kernel; no DOS pointers in bootinfo (BI_F_NATIVE: the kernel's own
 * DOS gives them). GLOS is the shell and the agent at once: the resident stub (stub.asm) runs what the kernel says
 * in the system VM, and at GLOS's end stops or restarts the PC (stub.asm's native_end). GLOS.CFG beside GLOS's
 * files: [boot] for the menu, [shell] comspec, autoexec, envsize and options, its [program NAME.EXT] sections
 * (profiles, §11.2) and what the kernel needs before it reads the file itself. Progress goes to COM1 and the
 * screen as GLOS-BOOT lines; refusals as GLOS-REFUSE.
 *
 * (The same sources built without -dNATIVE were GLOS.EXE, GLOS started from DOS, with its XMS mode, /RUN and
 * /SHELL: gone with hosted mode's end, step 7c.) */
#include <conio.h>
#include <dos.h>
#include <io.h>
#include <i86.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "glos/bootinfo.h"
#include "glos/config.h"
#include "inflate.h"
#include "unpack32.h"
#include "unpack32.inc"                         /* (build/ow/native's: the unpacker as bytes, the Makefile's) */
#include "xmrecv.h"
#include "../kernel/disk/letters.h"

#ifndef GLOS_BUILD
#define GLOS_BUILD "unknown"
#endif

extern int __cdecl cpu_is486(void);
extern int __cdecl cpu_v86(void);
extern int __cdecl cpu_id1(unsigned long *eax, unsigned long *edx);
extern int __cdecl bios_e820(void *buf20, unsigned long *cont);
extern unsigned long __cdecl vga_font(unsigned which);

/* The resident stub (stub.asm), in a segment of its own. */
extern struct stub_data __far __cdecl stub_data;
extern unsigned long __cdecl __far pm_enter(unsigned gdtr, unsigned long cr3, unsigned long src, unsigned long dst,
                                            unsigned long file_dwords, unsigned long bss_dwords,
                                            unsigned long entry, unsigned long arg);
extern unsigned long __cdecl __far glos_call(unsigned fn, unsigned long arg);
extern void __cdecl __far stub_resident(void);
/* Labels in the stub: declared as far functions, for their offsets in its segment. */
extern void __cdecl __far pm_ret(void);
extern void __cdecl __far vm_resume(void);
extern void __cdecl __far vm_state(void);
extern void __cdecl __far glos_bp_call(void);
extern void __cdecl __far glos_bp_xms(void);
extern void __cdecl __far glos_kill(void);
extern void __cdecl __far glos_kill_top(void);
extern void __cdecl __far glos_bp_dpmi(void);
extern void __cdecl __far glos_bp_nest(void);
extern void __cdecl __far glos_bp_raw(void);
extern void __cdecl __far glos_retf(void);
extern void __cdecl __far glos_int21(void);
extern void __cdecl __far glos_rmcb(void);
extern void __cdecl __far glos_bp_term(void);
extern void __cdecl __far glos_detached(void);
extern void __cdecl __far stub_end(void);

static unsigned stub_off(void (__cdecl __far *f)(void))
{
    union { void (__cdecl __far *f)(void); unsigned long l; } u;
    u.f = f;
    return (unsigned)u.l;
}

static unsigned long far_addr(const void __far *p)
{
    return ((unsigned long)FP_SEG(p) << 16) | FP_OFF(p);
}

/* ---- COM1 */

static unsigned con_base = 0x3F8;              /* the loader's console (the native rescue): COM1, or COM2 where GLOS.CFG's
                                                   cable link has COM1 (as the kernel's safe start, scon.c) */
static int con_quiet;                           /* (an XMODEM receive has the console's port: no log lines on it) */

static void put(char c)
{
    long spin = 0;
    if (con_quiet && con_base == 0x3F8)
        return;
    while (!(inp(0x3FD) & 0x20) && ++spin < 100000L) ;
    outp(0x3F8, c);
}

static void con_put(unsigned char c)
{
    long spin = 0;
    while (!(inp(con_base + 5) & 0x20) && ++spin < 100000L) ;
    outp(con_base, c);
}

/* GLOSLDR.SYS has no DOS to print through, and a PC it is first tried on has no serial cable as a rule: its lines
   go to the screen too, by the BIOS's teletype, so that a start that stops says where (the owner's PCChips M925G,
   2026-11-23: a USB stick that didn't start, and nothing to tell how far it came). */
static void screen(char c)
{
    union REGS r;
    r.h.ah = 0x0E, r.h.al = (unsigned char)c;
    r.x.bx = 0x0007;
    int86(0x10, &r, &r);
}

static void say(const char *fmt, ...)
{
    char b[160];
    const char *p;
    va_list ap;
    va_start(ap, fmt);
    vsprintf(b, fmt, ap);
    va_end(ap);
    for (p = b; *p; p++) put(*p), screen(*p);
    put('\r'); put('\n');
    screen('\r'); screen('\n');
}

/* A line to the serial port alone (the start-up menu's, while the screen is the menu's). */
static void log_line(const char *fmt, ...)
{
    char b[160];
    const char *p;
    va_list ap;
    va_start(ap, fmt);
    vsprintf(b, fmt, ap);
    va_end(ap);
    for (p = b; *p; p++) put(*p);
    put('\r'); put('\n');
    if (con_base != 0x3F8 && !con_quiet) {      /* (the console on COM2: the menu's lines there too) */
        for (p = b; *p; p++) con_put((unsigned char)*p);
        con_put('\r'), con_put('\n');
    }
}

static const char *refused_why;                 /* (the last refusal's reason: a kernel's file, native_main's
                                                   fallback to the usual one) */
static int refuse(const char *why)
{
    say("GLOS-REFUSE reason=%s", why);
    refused_why = why;
    return 2;
}

/* ---- A20 */

static int a20_on(void)
{
    unsigned char far *lo = (unsigned char far *)MK_FP(0x0000, 0x0500);
    unsigned char far *hi = (unsigned char far *)MK_FP(0xFFFF, 0x0510);
    unsigned char sl = *lo, sh = *hi;
    int on;
    *lo = 0x5A;
    *hi = 0xA5;
    on = *lo == 0x5A;
    *hi = sh;
    *lo = sl;
    return on;
}

static void kbc_wait(void)
{
    long spin = 0;
    while ((inp(0x64) & 2) && ++spin < 100000L) ;
}

static void a20_set(int on)
{
    unsigned char p92 = (unsigned char)inp(0x92);
    _disable();
    outp(0x92, on ? ((p92 | 2) & ~1) : (p92 & ~3));     /* fast A20, never the reset bit */
    if (a20_on() != on) {
        kbc_wait(); outp(0x64, 0xD1);
        kbc_wait(); outp(0x60, on ? 0xDF : 0xDD);
        kbc_wait();
    }
    _enable();
}

/* ---- memory */

static struct bootinfo bi;

/* The start-up menu's F8 (docs/v1/native-dos.md, the boot manager; the owner's entries, 2026-12-01): how GLOS starts
   this time. Applied as the bootinfo is finished, after GLOS.CFG's settings are in it: never written to the file. */
enum { OPT_NORMAL, OPT_SAFE, OPT_SAFE_TEXT, OPT_TEXT, OPT_VERBOSE, OPT_DASH, OPT_DESK, OPT_N };
static int boot_opt;
static const char *const opt_word[OPT_N] = { "normal", "safe", "safe-text", "text", "verbose", "dashboard", "desktop" };
static int cfg_shell;                           /* (2027-01-01, D1) GLOS.CFG's [boot] shell: 0 desktop, 1 dashboard,
                                                   2 console */

static void aside(const char *line)            /* (one more setting set aside: bootinfo's cfg_aside) */
{
    size_t n = strlen(bi.cfg_aside);

    if (n + strlen(line) + 2 <= sizeof bi.cfg_aside)
        sprintf(bi.cfg_aside + n, "%s%s", n ? "\n" : "", line);
}

static void boot_opt_apply(void)
{
    if (boot_opt == OPT_SAFE || boot_opt == OPT_SAFE_TEXT) {
        /* GLOS's own drivers set aside: the disks by the BIOS, no cache, every device left to DOS, the card by
           its BIOS alone, no background programs */
        bi.flags |= BI_F_SAFE | BI_F_BIOSDISK;
        bi.cache_mode = BI_CACHE_OFF;
        strcpy(bi.dev_off, "all");
        bi.display_flags |= BI_DISPLAY_NOACCEL;
        aside("devices.off=all");
        aside("display.accel=off");
        aside("display.write_combining=off");
        aside("display.clocks=bios");
        aside("cache.driver=bios");
        aside("usb.enabled=off");
        aside("services.run=");
        if (bi.display_w && boot_opt == OPT_SAFE) {     /* (a desktop asked for: 640 x 480, 16 bits at most, as
                                                           Windows' safe mode has the VGA's) */
            char m[32];

            bi.display_w = 640, bi.display_h = 480;
            if (bi.display_bpp > 16)
                bi.display_bpp = 16;
            sprintf(m, "display.mode=640x480x%lu", (unsigned long)bi.display_bpp);
            aside(m);
        }
    }
    if (boot_opt == OPT_SAFE_TEXT || boot_opt == OPT_TEXT) {
        bi.flags |= BI_F_NODESK;                /* (no desktop this start) */
        bi.display_w = bi.display_h = bi.display_bpp = 0;
        aside("display.mode=none");
    }
    if (boot_opt == OPT_VERBOSE)
        bi.flags |= BI_F_VERBOSE;
    /* (2027-01-01, the dashboard's D1) This start's shell: F8's or BOOTNEXT's dashboard or desktop, for the kernel
       (kcfg_shell_mode) over [boot] shell; and [boot] shell = console a text start unless one of those two was
       chosen, [display] mode set aside for it, not changed in the file */
    if (boot_opt == OPT_DASH)
        bi.flags |= BI_F_SHELL_DASH;
    else if (boot_opt == OPT_DESK)
        bi.flags |= BI_F_SHELL_DESK;
    else if (cfg_shell == 2) {
        bi.flags |= BI_F_SHELL_CON | BI_F_NODESK;
        if (bi.display_w) {
            bi.display_w = bi.display_h = bi.display_bpp = 0;
            aside("display.mode=none");
        }
    }
}
static unsigned buf_seg, tab_seg;                       /* the kernel image and the first page tables */
static int shell;                                       /* GLOS is the shell and the agent (all but /ROUNDTRIP) */

static void add_range(unsigned long base, unsigned long len, unsigned long type)
{
    if (bi.n_ranges < BI_MEM_RANGES && len) {
        bi.range[bi.n_ranges].base = base;
        bi.range[bi.n_ranges].length = len;
        bi.range[bi.n_ranges].type = type;
        bi.n_ranges++;
    }
}

/* Raw mode: free memory above 1 MB from E820h, else E801h, else 88h. */
static int raw_memory(void)
{
    struct { unsigned long base_lo, base_hi, len_lo, len_hi, type; } e;
    unsigned long cont = 0;
    union REGS r;
    int n = 0;
    do {
        memset(&e, 0, sizeof e);
        if (!bios_e820(&e, &cont))
            break;
        n++;
        if (e.type == 1 && !e.base_hi && e.base_lo >= 0x100000UL)
            add_range(e.base_lo, e.len_hi ? 0xFFFFF000UL - e.base_lo : e.len_lo, BI_MEM_FREE);
    } while (cont && n < 64);
    if (n) {
        say("GLOS-BOOT step=memory mode=raw source=e820 entries=%d", n);
        return 0;
    }
    r.x.ax = 0xE801;
    int86(0x15, &r, &r);
    if (!r.x.cflag && (r.x.ax || r.x.cx)) {
        unsigned long below16 = r.x.ax ? r.x.ax : r.x.cx, above16 = r.x.ax ? r.x.bx : r.x.dx;
        add_range(0x100000UL, below16 * 1024UL, BI_MEM_FREE);
        if (above16) add_range(0x1000000UL, above16 * 65536UL, BI_MEM_FREE);
        say("GLOS-BOOT step=memory mode=raw source=e801");
        return 0;
    }
    r.h.ah = 0x88;
    int86(0x15, &r, &r);
    if (!r.x.cflag && r.x.ax) {
        add_range(0x100000UL, r.x.ax * 1024UL, BI_MEM_FREE);
        say("GLOS-BOOT step=memory mode=raw source=88");
        return 0;
    }
    return -1;
}

#define KCHUNK 32768UL                          /* the kernel image goes up this much at a time */
#define KERNEL_PACKED 0x5A4F4C47UL              /* "GLOZ": GLOSK.BIN packed (tools/packkernel.py) */
#define KERNEL_PACKED_X 0x584F4C47UL            /* "GLOX": ... its near calls and jumps turned first (pk_calls) */
#define KERNEL_PACKED_L 0x4C4F4C47UL            /* "GLOL": ... and LZMA's, not deflate (packkernel.py --lzma, 12-24) */

/* bytes (even) of the buffer at seg:0 to the kernel's place in extended memory, at off: 0, or -1. INT 15h 87h: the
   BIOS's block move, a descriptor each way. */
static int kernel_up(unsigned seg, unsigned long off, unsigned long bytes)
{
    static unsigned char g[48];
    unsigned long src = (unsigned long)seg << 4, dst = bi.kernel_phys + off;
    union REGS r;
    struct SREGS sr;
    memset(g, 0, sizeof g);
    g[16] = g[24] = 0xFF, g[17] = g[25] = 0xFF;                 /* limits */
    g[18] = (unsigned char)src, g[19] = (unsigned char)(src >> 8), g[20] = (unsigned char)(src >> 16);
    g[26] = (unsigned char)dst, g[27] = (unsigned char)(dst >> 8), g[28] = (unsigned char)(dst >> 16);
    g[31] = (unsigned char)(dst >> 24);
    g[21] = g[29] = 0x93;                       /* data, writable, present */
    segread(&sr);
    sr.es = sr.ds;
    r.h.ah = 0x87;
    r.x.cx = (unsigned)(bytes >> 1);
    r.x.si = (unsigned)g;
    int86x(0x15, &r, &r, &sr);
    return r.x.cflag || r.h.ah ? -1 : 0;
}

/* ---- the GDT the kernel starts with (supervisor.md §3.1: 08h, 10h, 38h, 40h) */

static unsigned char gdt[8 * 13];
static struct { unsigned short limit; unsigned long base; } gdtr;

static void set_desc(int sel, unsigned long base, unsigned long limit, unsigned char access, unsigned char flags)
{
    unsigned char *e = gdt + sel;
    e[0] = (unsigned char)limit; e[1] = (unsigned char)(limit >> 8);
    e[2] = (unsigned char)base; e[3] = (unsigned char)(base >> 8); e[4] = (unsigned char)(base >> 16);
    e[5] = access;
    e[6] = (unsigned char)(((limit >> 16) & 0x0F) | (flags & 0xF0));
    e[7] = (unsigned char)(base >> 24);
}

static void far *phys(unsigned long p) { return MK_FP((unsigned)(p >> 4), (unsigned)(p & 15)); }
static void poke32(unsigned long p, unsigned long v) { *(unsigned long far *)phys(p) = v; }

/* KEYS\name in GLOS's folder (self: a file's path there, native_main's), into buf (at most max bytes); the length
   read. */
static unsigned long read_key_file(const char *self, const char *name, void *buf, unsigned max)
{
    char path[128];
    const char *slash = strrchr(self, '\\');
    size_t n = slash ? (size_t)(slash - self + 1) : 0;
    FILE *f;
    unsigned got;
    memcpy(path, self, n);
    strcpy(path + n, "KEYS\\");
    strcat(path, name);
    if (!(f = fopen(path, "rb")))
        return 0;
    got = (unsigned)fread(buf, 1, max, f);
    fclose(f);
    return got;
}

/* GLOSK.BIN in GLOS's folder (or another for this start: BOOTNEXT's once, or GLOSK.PRV, the start count's) */
static char kname[13] = "GLOSK.BIN";
static void kernel_path(char *out, const char *self)
{
    const char *slash = strrchr(self, '\\');
    size_t n = slash ? (size_t)(slash - self + 1) : 0;
    memcpy(out, self, n);
    strcpy(out + n, kname);
}

/* [cache] enabled's words, and /CACHE='s: BI_CACHE_*, or -1. */
static int cache_word(const char *v)
{
    if (!stricmp(v, "off")) return BI_CACHE_OFF;
    if (!stricmp(v, "on")) return BI_CACHE_ON;
    if (!stricmp(v, "verify")) return BI_CACHE_VERIFY;
    if (!stricmp(v, "count")) return BI_CACHE_COUNT;
    return -1;
}

/* A flag that only sets a bootinfo bit: from the command line, or GLOS.CFG's
   [shell] options (a SHELL= line has no room for them). /CACHE=ON|OFF|VERIFY|COUNT
   overrides [cache] enabled (the tests' runs with the cache on and off), and
   /STUBPAGE=OFF|AUTO|SEGMENT [memory] stub_page (docs/upper-memory.md). */
static int flag_arg(const char *a)
{
    if (!stricmp(a, "/ROUNDTRIP")) bi.flags |= BI_F_ROUNDTRIP;
    else if (!stricmp(a, "/BIOSDISK")) bi.flags |= BI_F_BIOSDISK;
    else if (!stricmp(a, "/GDB")) bi.flags |= BI_F_GDB;
    else if (!stricmp(a, "/SELFTEST")) bi.flags |= BI_F_SELFTEST;
    else if (!stricmp(a, "/NOVME")) bi.flags |= BI_F_NOVME;
    else if (!stricmp(a, "/AGENT")) bi.flags |= BI_F_AGENT;
    else if (!stricmp(a, "/DPMITRACE")) bi.flags |= BI_F_DPMITRACE;
    else if (!stricmp(a, "/DIRECT")) bi.flags |= BI_F_DIRECT;
    else if (!stricmp(a, "/VERBOSE")) bi.flags |= BI_F_VERBOSE;
    else if (!stricmp(a, "/SHAREIRQ")) bi.flags |= BI_F_SHAREIRQ;
    else if (!stricmp(a, "/RTLCPLUS")) bi.flags |= BI_F_RTLCPLUS;
    else if (!stricmp(a, "/KMODLATE")) bi.flags |= BI_F_KMODLATE;
    else if (!strnicmp(a, "/CACHE=", 7) && cache_word(a + 7) >= 0) bi.cache_mode = (unsigned long)cache_word(a + 7);
    else if (!strnicmp(a, "/STUBPAGE=", 10) && cfg_page(a + 10) >= 0) bi.stub_page = (unsigned long)cfg_page(a + 10);
    else return 0;
    return 1;
}

static char cfg_blaster[48];                    /* [sound] blaster = ..., in place of the environment's BLASTER */
static unsigned char profiles_full;            /* (the profiles' table full: said once) */

/* The BIOS's hard disks (INT 13h 08h, 41h, 48h; the count at 0040:0075): the
   disk cache's (bootinfo v5; no DOS under the loader, so no SMARTDRV: smartdrv
   stays 0). Read only; ES:DI zero for 08h, as some BIOSes want. A disk whose 08h fails or
   says no sectors a track (bench F's Award BIOS of 2005: CX FFC0h for a 60 GB
   disk) is kept if the extensions (41h, 48h) give its size: its geometry is then
   0/0/0, and the cache takes only its LBA calls. */
static void disks_probe(void)
{
    static unsigned char p48[30];
    union REGS r;
    struct SREGS sr;
    unsigned n = *(unsigned char __far *)MK_FP(0x40, 0x75), i, fl;
    struct bi_disk *d;

    if (bi.n_disks)                             /* (asked already: a native start's letters) */
        return;
    for (i = 0; i < n && bi.n_disks < BI_DISKS; i++) {
        d = &bi.disks[bi.n_disks];
        segread(&sr);
        memset(&r, 0, sizeof r);
        sr.es = 0;
        r.h.ah = 0x08;
        r.h.dl = (unsigned char)(0x80 + i);
        int86x(0x13, &r, &r, &sr);
        d->dl = 0x80 + i;
        if (r.x.cflag || !(r.h.cl & 63)) {
            d->cyls = d->heads = d->spt = 0;
        } else {
            d->cyls = (unsigned long)(r.h.ch | ((r.h.cl & 0xC0) << 2)) + 1;
            d->heads = (unsigned long)r.h.dh + 1;
            d->spt = r.h.cl & 63;
        }
        d->sectors_lo = d->cyls * d->heads * d->spt;
        d->sectors_hi = 0;
        d->bps = 512;
        d->flags = 0;
        memset(&r, 0, sizeof r);
        r.h.ah = 0x41;
        r.x.bx = 0x55AA;
        r.h.dl = (unsigned char)d->dl;
        int86(0x13, &r, &r);
        if (!r.x.cflag && r.x.bx == 0xAA55 && (r.x.cx & 1)) {
            d->flags |= BI_DISK_EDD;
            memset(p48, 0, sizeof p48);
            *(unsigned *)p48 = 0x1A;
            segread(&sr);
            memset(&r, 0, sizeof r);
            r.h.ah = 0x48;
            r.h.dl = (unsigned char)d->dl;
            sr.ds = FP_SEG((void __far *)p48);
            r.x.si = FP_OFF((void __far *)p48);
            int86x(0x13, &r, &r, &sr);
            fl = *(unsigned *)(p48 + 2);
            if (!r.x.cflag && (*(unsigned long *)(p48 + 16) || *(unsigned long *)(p48 + 20))) {
                d->flags |= BI_DISK_PARAMS | ((fl & 4) ? BI_DISK_REMOVE : 0);
                d->sectors_lo = *(unsigned long *)(p48 + 16);
                d->sectors_hi = *(unsigned long *)(p48 + 20);
                d->bps = *(unsigned *)(p48 + 24);
            }
        }
        if (!d->spt && !(d->flags & BI_DISK_PARAMS))
            continue;                           /* (neither 08h's geometry nor 48h's size: not a disk to us) */
        say("GLOS-BOOT disk dl=%02lx chs=%lu/%lu/%lu sectors=%lu bps=%lu flags=%lx", d->dl, d->cyls, d->heads, d->spt,
            d->sectors_lo, d->bps, d->flags);
        bi.n_disks++;
    }
}

/* A packed GLOSK.BIN (tools/packkernel.py): unpacked through the low buffer, which is the unpacker's window, a
   buffer's worth at a time on to the image's place in extended memory. */
static FILE *pk_file;
static unsigned pk_seg;
static unsigned long pk_at, pk_left, pk_a = 1, pk_b;       /* (the image's Adler-32 as it goes by) */
static unsigned long pk_size;                   /* the image's bytes */
static int pk_turned;                           /* "GLOX": its calls are to be put back */

/* A block of the image (n bytes at w, the image's bytes from base on): its near calls' and jumps' distances from
   the targets' places packkernel.py gave them (back 1: to those places again). The rule is packkernel.py's,
   which says why: E8h or E9h with its four bytes inside the block and ten bytes or more before the image's end,
   the five bytes stepped over whether changed or not; a value v at place p of an image of size bytes changes if
   -p <= v < size. */
static void pk_calls(unsigned char far *w, unsigned n, unsigned long base, int back)
{
    unsigned i = 0;
    while (i + 5 <= n) {
        unsigned char op = w[i];
        long p = (long)(base + i), v, size = (long)pk_size;
        if ((op != 0xE8 && op != 0xE9) || p + 10 >= size) {
            i++;
            continue;
        }
        v = (long)((unsigned long)w[i + 1] | (unsigned long)w[i + 2] << 8 | (unsigned long)w[i + 3] << 16
                   | (unsigned long)w[i + 4] << 24);
        if (v >= -p && v < size) {
            if (back)
                v = v < size - p ? v + p : v - size;
            else
                v = v >= 0 ? v - p : v + size;
            w[i + 1] = (unsigned char)v, w[i + 2] = (unsigned char)(v >> 8);
            w[i + 3] = (unsigned char)(v >> 16), w[i + 4] = (unsigned char)(v >> 24);
        }
        i += 5;
    }
}

static unsigned pk_fill(const unsigned char **p, void *ctx)
{
    static unsigned char chunk[2048];
    unsigned n = pk_left > sizeof chunk ? sizeof chunk : (unsigned)pk_left;
    (void)ctx;
    n = (unsigned)fread(chunk, 1, n, pk_file);
    pk_left -= n;
    *p = chunk;
    return n;
}

static int pk_flush(unsigned n, void *ctx)
{
    unsigned char far *w = MK_FP(pk_seg, 0);
    unsigned i = 0, k;
    (void)ctx;
    if (pk_turned)                              /* (the calls put back in the window itself, for the sum and the
                                                   copy; then turned again: the stream's later bytes are copies
                                                   of the window's as the stream had them) */
        pk_calls(w, n, pk_at, 0);
    while (i < n) {                             /* (5552 bytes at most between the remainders: the sums fit 32 bits) */
        k = n - i > 5552 ? 5552 : n - i;
        while (k--) {
            pk_a += w[i++];
            pk_b += pk_a;
        }
        pk_a %= 65521UL;
        pk_b %= 65521UL;
    }
    if (kernel_up(pk_seg, pk_at, ((unsigned long)n + 1) & ~1UL) != 0)
        return -1;
    if (pk_turned)
        pk_calls(w, n, pk_at, 1);
    pk_at += n;
    return 0;
}

/* The GDT pm_enter loads: flat code and data, and the stub's and the loader's 16-bit segments (38h, 60h) for the
   way back to real mode. (Before the LZMA unpacker's round trip, and before the kernel's start.) */
static void gdt_set(void)
{
    struct SREGS sr;
    segread(&sr);
    bi.cs_base = (unsigned long)FP_SEG(&stub_data) << 4;
    bi.ds_base = (unsigned long)sr.ds << 4;
    set_desc(0x08, 0, 0xFFFFF, 0x9A, 0xC0);
    set_desc(0x10, 0, 0xFFFFF, 0x92, 0xC0);
    set_desc(BOOT_SEL_CODE16, bi.cs_base, 0xFFFF, 0x9A, 0x00);
    set_desc(BOOT_SEL_DATA16, bi.ds_base, 0xFFFF, 0x92, 0x00);
    gdtr.limit = sizeof gdt - 1;
    gdtr.base = bi.ds_base + (unsigned)gdt;
}

/* Free memory (raw_memory's ranges) from lo to hi, all of it in one range: 1, else 0. */
static int ext_free(unsigned long lo, unsigned long hi)
{
    unsigned i;
    for (i = 0; i < bi.n_ranges; i++)
        if (bi.range[i].type == BI_MEM_FREE && bi.range[i].base <= lo && hi - bi.range[i].base <= bi.range[i].length)
            return 1;
    return 0;
}

/* (2026-12-24, the owner's choice: the setup floppies were full) A "GLOL" image (packkernel.py --lzma): its LZMA
   stream (len bytes, the file's next) to extended memory above the image's place and its bss, the unpacker
   (unpack32.inc) after it, then its room and its stack; then a round trip into it in protected mode with paging
   off (pm_enter with no page directory), which unpacks the image into its place, puts its calls back and comes
   back with its Adler-32. 0, or the word for a refusal. */
static const char *lzma_up(FILE *f, unsigned long file_size, unsigned long total, unsigned long len,
                           unsigned long adler)
{
    static struct unpack32_args ua;
    static unsigned char chunk[2048];
    struct SREGS sr;
    unsigned long s_at = (total + 0xFFF) & ~0xFFFUL, u_at, r_at, top, b, ret;
    u_at = (s_at + len + 0xFFF) & ~0xFFFUL;     /* (offsets from bi.kernel_phys) */
    r_at = (u_at + UNPACK32_BIN_SIZE + 0xFFF) & ~0xFFFUL;
    top = r_at + UNPACK32_ROOM + 0x1000;        /* (its stack: 4 KB above its room) */
    if (!ext_free(bi.kernel_phys, bi.kernel_phys + top))
        return "no-memory-unpack";
    for (b = 0; b < len; ) {                    /* the stream, 32 KB at a time through the low buffer */
        unsigned n = (unsigned)(len - b > KCHUNK ? KCHUNK : len - b), got, k;
        for (got = 0; got < n; got += k) {
            k = n - got > sizeof chunk ? sizeof chunk : n - got;
            if (fread(chunk, 1, k, f) != k)
                return "short-kernel";
            _fmemcpy(MK_FP(buf_seg, got), chunk, k);
        }
        if (kernel_up(buf_seg, s_at + b, ((unsigned long)n + 1) & ~1UL) != 0)
            return "kernel-copy";
        b += n;
    }
    _fmemcpy(MK_FP(buf_seg, 0), unpack32_bin, UNPACK32_BIN_SIZE);
    if (kernel_up(buf_seg, u_at, (UNPACK32_BIN_SIZE + 1) & ~1UL) != 0)
        return "kernel-copy";
    ua.stack_top = bi.kernel_phys + top;
    ua.ret_off = stub_off(pm_ret);
    ua.out = bi.kernel_phys, ua.out_size = file_size;
    ua.in = bi.kernel_phys + s_at, ua.in_size = len;
    ua.state = bi.kernel_phys + r_at, ua.state_size = UNPACK32_ROOM;
    a20_set(1);                                 /* (INT 15h 87h leaves A20 off on many BIOSes: on again, or the
                                                   unpacker's every address with bit 20 wraps: its image over the
                                                   loader at 64 KB, 86Box's bf6 2026-12-24) */
    if (!a20_on())
        return "a20";
    gdt_set();
    segread(&sr);
    say("GLOS-BOOT step=unpack lzma=%lu stream=%08lx unpacker=%08lx", len, ua.in, bi.kernel_phys + u_at);
    ret = pm_enter((unsigned)&gdtr, 0, 0, 0, 0, 0, bi.kernel_phys + u_at, ((unsigned long)sr.ds << 4) + (unsigned)&ua);
    say("GLOS-BOOT step=unpacked sum=%08lx want=%08lx", ret, adler);
    if (ret != adler)
        return "bad-kernel";                    /* (the file is damaged: a floppy's read errors, a copy cut short) */
    return 0;
}

static int memory_done;                         /* (raw_memory's map made: glos_main's first try) */

/* self: a file's path in GLOS's folder (native_main's), where GLOSK.BIN and KEYS\ are. */
static int glos_main(const char *self)
{
    struct SREGS sr;
    union REGS r;
    struct { unsigned long magic, entry, file_size, total; } hdr;
    struct { unsigned long length, adler; } packed;
    int is_packed = 0;
    unsigned long eax_, edx_, buf_phys, tab_phys, a, ret;
    unsigned i, pages;
    char path[128];
    FILE *f;

    if (shell)                                  /* the shell, and the agent: SSH commands (supervisor.md §17.3) */
        bi.flags |= BI_F_SHELL | BI_F_VM | BI_F_AGENT;

    /* Refusals (supervisor.md §2.1). */
    if (!cpu_is486()) return refuse("cpu");
    if (cpu_v86()) return refuse("v86");
    bi.flags |= BI_F_NATIVE;
    if (strcmp(kname, "GLOSK.BIN"))             /* (BOOTNEXT's kernel, or GLOSK.PRV: the start count left be) */
        bi.flags |= BI_F_OTHERKERNEL;
    bi.cpu_family = 4;
    if (cpu_id1(&eax_, &edx_)) {
        bi.cpu_family = (eax_ >> 8) & 15;
        bi.cpuid_edx = edx_;
    }
    r.h.ah = 0x0F; int86(0x10, &r, &r);
    bi.video_mode = r.h.al & 0x7F;
    bi.font16 = vga_font(6);                                /* for glos shot: the card's own glyphs */
    bi.font14 = vga_font(2);
    bi.font8 = vga_font(3);                                 /* characters 00h-7Fh ... */
    bi.font8hi = vga_font(4);                               /* ... and 80h-FFh */
    bi.pic_mask = inp(0x21) | ((unsigned long)inp(0xA1) << 8);
    say("GLOS-BOOT step=checks cpu=%lu cpuid_edx=%08lx", bi.cpu_family, bi.cpuid_edx);

    /* The kernel image. */
    kernel_path(path, self);
    f = fopen(path, "rb");
    if (!f || fread(&hdr, sizeof hdr, 1, f) != 1
        || (hdr.magic != KERNEL_MAGIC && hdr.magic != KERNEL_PACKED && hdr.magic != KERNEL_PACKED_X
            && hdr.magic != KERNEL_PACKED_L))
        return refuse("no-kernel");
    if (hdr.magic != KERNEL_MAGIC) {            /* (the image's own header's figures, then the stream's) */
        if (fread(&packed, sizeof packed, 1, f) != 1)
            return refuse("no-kernel");
        is_packed = 1;
    }
    if (!buf_seg && _dos_allocmem(KCHUNK >> 4, &buf_seg) != 0)  /* (the image goes up a piece at a time, below;
                                                   the first try's buffer again for a second: native_main's) */
        return refuse("no-low-memory");
    buf_phys = (unsigned long)buf_seg << 4;
    bi.kernel_size = hdr.file_size;
    bi.kernel_total = (hdr.total + 0xFFF) & ~0xFFFUL;
    if (is_packed)
        say("GLOS-BOOT step=kernel file=%lu total=%lu packed=%lu", hdr.file_size, bi.kernel_total, packed.length);
    else
        say("GLOS-BOOT step=kernel file=%lu total=%lu", hdr.file_size, bi.kernel_total);

    /* Memory (raw mode: no DOS, no HIMEM; bootinfo's XMS fields stay 0), then A20. Once: a second try (native_main's
       fallback to the usual kernel) has the map already, and A20 as the first left it, not as the BIOS did. */
    if (!memory_done) {
        bi.a20_initial = a20_on();
        bi.mode = BI_MODE_RAW;
        if (raw_memory() != 0) return refuse("no-memory-map");
        memory_done = 1;
    }
    bi.kernel_phys = 0x110000UL;                /* above the HMA */
    a20_set(1);
    if (!a20_on()) return refuse("a20");
    say("GLOS-BOOT step=a20 initial=%lu now=1", bi.a20_initial);

    /* The image into its place in extended memory, 32 KB at a time through a buffer in low memory (by INT 15h
       87h): the kernel outgrew the low memory a copy of it whole needed (M9). */
    if (hdr.magic == KERNEL_PACKED_L) {
        const char *why = lzma_up(f, hdr.file_size, bi.kernel_total, packed.length, packed.adler);
        fclose(f);
        if (why)
            return refuse(why);
        a = hdr.file_size;
    } else if (is_packed) {
        int r;
        pk_file = f, pk_seg = buf_seg, pk_at = 0, pk_left = packed.length;
        pk_a = 1, pk_b = 0;                     /* (the sum from its start: a second try's too) */
        pk_size = hdr.file_size, pk_turned = hdr.magic == KERNEL_PACKED_X;
        r = inflate_stream(pk_fill, pk_flush, 0, (unsigned char far *)MK_FP(buf_seg, 0));
        fclose(f);
        if (r == -2)
            return refuse("kernel-copy");
        if (r != 0 || pk_at != hdr.file_size || ((pk_b << 16) | pk_a) != packed.adler)
            return refuse("bad-kernel");        /* (the file is damaged: a floppy's read errors, a copy cut short) */
        a = hdr.file_size;
    } else {
    /* (the image's Adler-32 as it goes by, of its bytes from 24, against its header's (KERNEL_SUM): a damaged
       file refused, not jumped into. A kernel from before the sum has no "ASUM" there, and isn't checked) */
    unsigned long sa = 1, sb = 0, want = 0;
    int summed = 0;
    fseek(f, 0, SEEK_SET);
    for (a = 0; a < hdr.file_size; ) {
        static unsigned char chunk[2048];
        unsigned long piece = hdr.file_size - a > KCHUNK ? KCHUNK : hdr.file_size - a, b;
        for (b = 0; b < piece; ) {
            unsigned n = (unsigned)(piece - b > sizeof chunk ? sizeof chunk : piece - b), i = 0;
            if (fread(chunk, 1, n, f) != n) break;
            _fmemcpy(phys(buf_phys + b), chunk, n);
            if (a + b == 0 && n >= 24 && *(unsigned long *)(chunk + 16) == KERNEL_SUM && hdr.entry >= 24) {
                summed = 1;
                want = *(unsigned long *)(chunk + 20);
                i = 24;
            }
            if (summed) {                       /* (2,048 bytes at most: b stays below 2^32 before the modulo) */
                for (; i < n; i++) {
                    sa += chunk[i];
                    sb += sa;
                }
                sa %= 65521UL;
                sb %= 65521UL;
            }
            b += n;
        }
        if (b != piece) break;
        if (kernel_up(buf_seg, a, (piece + 1) & ~1UL) != 0) {
            fclose(f);
            return refuse("kernel-copy");
        }
        a += piece;
    }
    fclose(f);
    if (a == hdr.file_size && summed && ((sb << 16) | sa) != want) {
        say("GLOS-BOOT step=kernel sum=%08lx want=%08lx", (sb << 16) | sa, want);
        return refuse("bad-kernel");            /* (the file is damaged: a disk's write lost, a copy cut short) */
    }
    }
    if (a != hdr.file_size) return refuse("short-kernel");
    a20_set(1);                                 /* (INT 15h 87h leaves A20 off on many BIOSes: on again) */
    if (!a20_on()) return refuse("a20");

    /* Page directory, the 0-4 MB table (0-10FFFFh identity) and the kernel's
       tables at 0xC0000000 (supervisor.md §4; KERNEL_TABLES of them since 2026-12-25: the image past 768 pages). */
    pages = (unsigned)(bi.kernel_total >> 12);
    if (pages > KERNEL_MAX_PAGES) return refuse("kernel-too-big");
    if (_dos_allocmem(((2 + KERNEL_TABLES) * 4096UL + 4096) >> 4, &tab_seg) != 0) return refuse("no-low-memory");
    tab_phys = (((unsigned long)tab_seg << 4) + 0xFFF) & ~0xFFFUL;
    for (a = 0; a < (2 + KERNEL_TABLES) * 4096UL; a += 4) poke32(tab_phys + a, 0);
    bi.pd_phys = tab_phys;
    poke32(tab_phys, (tab_phys + 0x1000) | 3);
    for (i = 0; i < KERNEL_TABLES; i++)          /* (the tables one after another: entry 0x100 + i the image's page i) */
        poke32(tab_phys + (KERNEL_PDE + i) * 4UL, (tab_phys + 0x2000 + i * 4096UL) | 3);
    for (i = 0; i < 0x110; i++)
        poke32(tab_phys + 0x1000 + i * 4UL, ((unsigned long)i << 12) | 3);
    for (i = 0; i < pages; i++)
        poke32(tab_phys + 0x2000 + (0x100 + (unsigned long)i) * 4UL, (bi.kernel_phys + ((unsigned long)i << 12)) | 3);

    bi.seed_len = read_key_file(self, "SEED.BIN", bi.seed, sizeof bi.seed);
    bi.hostkey_len = read_key_file(self, "HOSTKEY", bi.hostkey, sizeof bi.hostkey);
    bi.authkeys_len = read_key_file(self, "AUTHKEYS", bi.authkeys, sizeof bi.authkeys);
    say("GLOS-BOOT step=keys seed=%lu hostkey=%lu authkeys=%lu", bi.seed_len, bi.hostkey_len, bi.authkeys_len);
    bi.indos = bi.sda = bi.lol = 0;             /* (the kernel's own DOS's, when it makes them; boot_drive is
                                                   native_main's: the letter of the volume GLOS started from) */
    segread(&sr);
    bi.magic = BOOTINFO_MAGIC;
    bi.version = BOOTINFO_VERSION;
    bi.size = sizeof bi;
    bi.cs_base = (unsigned long)FP_SEG(&stub_data) << 4;    /* 38h: the stub's segment */
    bi.ds_base = (unsigned long)sr.ds << 4;
    bi.ret_off = stub_off(pm_ret);
    bi.vm_resume_off = stub_off(vm_resume);
    bi.vm_state_off = stub_off(vm_state);
    bi.bp_call_off = stub_off(glos_bp_call);
    bi.bp_xms_off = stub_off(glos_bp_xms);
    bi.kill_off = stub_off(glos_kill);
    bi.kill_sp = stub_off(glos_kill_top);
    {                                                   /* [sound] blaster = A220 I5 D1 H5 ...: the Sound Blaster */
        const char *b;
        bi.sb_irq = bi.sb_dma8 = bi.sb_dma16 = 0xFF;
        for (b = cfg_blaster; *b; b++)
            if (b == cfg_blaster || b[-1] == ' ') {
                switch (*b) {
                case 'A': case 'a': bi.sb_port = strtoul(b + 1, 0, 16); break;
                case 'I': case 'i': bi.sb_irq = strtoul(b + 1, 0, 10); break;
                case 'D': case 'd': bi.sb_dma8 = strtoul(b + 1, 0, 10); break;
                case 'H': case 'h': bi.sb_dma16 = strtoul(b + 1, 0, 10); break;
                case 'P': case 'p': bi.sb_mpu = strtoul(b + 1, 0, 16); break;
                }
            }
    }
    bi.bp_dpmi_off = stub_off(glos_bp_dpmi);
    bi.bp_nest_off = stub_off(glos_bp_nest);
    bi.bp_raw_off = stub_off(glos_bp_raw);
    bi.retf_off = stub_off(glos_retf);
    bi.int21_off = stub_off(glos_int21);
    bi.rmcb_off = stub_off(glos_rmcb);
    bi.bp_term_off = stub_off(glos_bp_term);
    bi.int2f_entry = (unsigned long)_psp << 16 | BI_INT2F_PSP;       /* (not in the stub: it moves, or leaves) */
    bi.detached_off = stub_off(glos_detached);
    bi.stub_paras = (stub_off(stub_end) + 15) >> 4;
    boot_opt_apply();                           /* (the start-up menu's F8: after GLOS.CFG's, before the cache's) */
    disks_probe();                              /* the disk cache's block buffer (4 KB and its DAP) is kept after */
    bi.cache_paras = (bi.cache_mode == BI_CACHE_ON || bi.cache_mode == BI_CACHE_VERIFY)
                     && bi.n_disks ? BI_CACHE_PARAS : 0;        /* the stub when it goes resident (P7: 8 KB) */
    stub_data.extra_paras = (unsigned short)bi.cache_paras;
    stub_data.a20init = (unsigned char)bi.a20_initial;      /* (its XMS fields, mode, xms, handles and nxms, stay 0) */
    gdt_set();
    say("GLOS-BOOT step=enter entry=%08lx", KERNEL_LINK + hdr.entry);

    ret = pm_enter((unsigned)&gdtr, bi.pd_phys, buf_phys, KERNEL_LINK + ((hdr.file_size + 3) & ~3UL), 0,
                   (bi.kernel_total - ((hdr.file_size + 3) & ~3UL)) >> 2, KERNEL_LINK + hdr.entry,
                   bi.ds_base + (unsigned)&bi);     /* (the image is there already: only its bss to clear) */
    if (ret != 0x10000UL) {                     /* (a round trip, /ROUNDTRIP's, comes back to real mode) */
        say("GLOS-BOOT step=back ret=%08lx", ret);
        return (int)ret;
    }
    /* Running in the system VM (V86 mode) under the kernel, as the shell and the agent: the stub, copied down to
       just above the PSP, runs what the kernel says from now on, and at GLOS's end stops or restarts the PC
       (stub.asm's native_end). This code never runs again (the loader's memory is the kernel's DOS's now). The
       copy must not overlap the stub where it is now. */
    if (FP_SEG(&stub_data) < _psp + 0x10 + bi.stub_paras) {
        say("GLOS-VM error=stub-layout seg=%04x psp=%04x", FP_SEG(&stub_data), _psp);
        return (int)glos_call(GLOS_CALL_LEAVE, 126);
    }
    say("GLOS-VM shell own autoexec=%s", bi.autoexec);
    stub_resident();                            /* (never returns) */
    return 0;
}

/* ---- GLOS.CFG */

static unsigned envsize = 1024;                         /* [shell] envsize: the master environment's size */

static void opt_str(char *dst, unsigned n, const char *v)
{
    strncpy(dst, v, n - 1);
    dst[n - 1] = 0;
}

/* A [program NAME.EXT] section's slot (a new one if it's not there yet), or
   NULL when they are all taken. */
static struct bi_profile *profile_slot(const char *name)
{
    struct bi_profile *p, *free_slot = NULL;
    for (p = bi.profiles; p < bi.profiles + BI_PROFILES; p++) {
        if (!p->name[0] && !free_slot)
            free_slot = p;
        if (p->name[0] && !stricmp(p->name, name))
            return p;
    }
    if (free_slot) {
        opt_str(free_slot->name, sizeof free_slot->name, name);
        strupr(free_slot->name);
    }
    return free_slot;
}

/* env = NAME=VALUE in a profile: after the strings it has (a later one for
   the same NAME wins in the EXEC's environment, which the kernel builds). */
static void profile_env(struct bi_profile *p, const char *v)
{
    unsigned n = 0, len = (unsigned)strlen(v);
    while (p->env[n])
        n += (unsigned)strlen(p->env + n) + 1;
    if (!strchr(v, '=') || n + len + 2 > sizeof p->env) {
        say("GLOS-WARN cfg-env program=%s env=\"%s\" (no '=' or no room)", p->name, v);
        return;
    }
    memcpy(p->env + n, v, len + 1);
    p->env[n + len + 1] = 0;
}

/* GLOS.CFG in GLOS's folder (self: a file's path there): [program NAME.EXT] sections (profiles), [net], [display],
   [sound], [cache], [memory], [devices] and [shell]; key = value lines. */
static void read_cfg(const char *self)
{
    char line[160], path[128], *k, *v, *e;
    const char *slash = strrchr(self, '\\');
    size_t n = slash ? (size_t)(slash - self + 1) : 0;
    int in_shell = 0, in_net = 0, in_display = 0, in_sound = 0, in_cache = 0, in_memory = 0, in_devices = 0;
    int in_boot = 0;
    struct bi_profile *prof = NULL;
    char sec[24], why[64];
    const struct cfg_key *ck;
    FILE *f;

    memcpy(path, self, n);
    strcpy(path + n, "GLOS.CFG");
    strncpy(bi.cfg_path, path, sizeof bi.cfg_path - 1);        /* (M9: the kernel keeps and writes it) */
    if (!(f = fopen(path, "r")))
        return;
    while (fgets(line, sizeof line, f)) {
        for (k = line; *k == ' ' || *k == '\t'; k++) ;
        if (*k == ';' || *k == '#' || !*k)
            continue;
        if (*k == '[') {
            for (v = k + 1, n = 0; *v && *v != ']' && n < sizeof sec - 1; v++)
                if (*v != ' ' || (n && sec[n - 1] != ' '))
                    sec[n++] = *v;
            sec[n] = 0;
            in_shell = !strnicmp(k, "[shell]", 7);
            in_net = !strnicmp(k, "[net]", 5);
            in_display = !strnicmp(k, "[display]", 9);
            in_sound = !strnicmp(k, "[sound]", 7);
            in_cache = !strnicmp(k, "[cache]", 7);
            in_memory = !strnicmp(k, "[memory]", 8);
            in_devices = !strnicmp(k, "[devices]", 9);
            in_boot = !strnicmp(k, "[boot]", 6);
            prof = NULL;
            if (!strnicmp(k, "[program", 8) && (e = strchr(k, ']')) != NULL) {
                *e = 0;
                for (v = k + 8; *v == ' ' || *v == '\t'; v++) ;
                if (*v && !(prof = profile_slot(v)) && !profiles_full++)
                    say("GLOS-WARN cfg-profiles max=%d", BI_PROFILES);      /* (once: the kernel reads every
                                                   section itself once it starts, these are for before; bench A's 36
                                                   [program] pins said it 20 times on the screen, 2026-12-09) */
            }
            continue;
        }
        if ((!in_shell && !prof && !in_net && !in_display && !in_sound && !in_cache && !in_memory && !in_devices
             && !in_boot) || !(v = strchr(k, '=')))
            continue;
        for (e = v; e > k && (e[-1] == ' ' || e[-1] == '\t'); e--) ;
        *e = 0;
        for (v++; *v == ' ' || *v == '\t'; v++) ;
        for (e = v + strlen(v); e > v && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' '); e--) ;
        *e = 0;
        if (!(ck = cfg_find(sec, k)) || cfg_check(ck, v, why, sizeof why) != 0) {      /* (the schema's rules: M9) */
            say("GLOS-WARN cfg-key section=%s key=%s%s%s", sec, k, ck ? " why=" : "", ck ? why : "");
            continue;
        }
        if (in_boot) {                          /* (2027-01-01, D1) shell = desktop | dashboard | console */
            if (!stricmp(k, "shell"))
                cfg_shell = !stricmp(v, "dashboard") ? 1 : !stricmp(v, "console") ? 2 : 0;
            continue;
        }
        if (in_display) {                       /* mode = WIDTHxHEIGHTxBITS: the desktop's (M6); none: text mode */
            unsigned w, h, b;                   /* accel = on | off: a Matrox card's drawing engine (M7) */
                                                /* gpu_watchdog = MS | off: how long the desktop waits for an app's
                                                   turn with the engine before ending it (M8; 500) */
            if (!stricmp(k, "mode") && !stricmp(v, "none")) {
                bi.display_w = bi.display_h = bi.display_bpp = 0;
            } else if (!stricmp(k, "mode") && sscanf(v, "%ux%ux%u", &w, &h, &b) == 3 && w >= 320 && w <= 4096 && h >= 200
                && h <= 4096 && (b == 8 || b == 16 || b == 24 || b == 32)) {   /* (24: an own mode's, the ViRGE's) */
                bi.display_w = w;
                bi.display_h = h;
                bi.display_bpp = b;
            } else if (!stricmp(k, "accel") && (!stricmp(v, "on") || !stricmp(v, "off"))) {
                bi.display_flags = !stricmp(v, "off") ? bi.display_flags | BI_DISPLAY_NOACCEL
                                                      : bi.display_flags & ~BI_DISPLAY_NOACCEL;
            } else if (!stricmp(k, "gpu_watchdog") && (!stricmp(v, "off") || (atol(v) >= 50 && atol(v) <= 60000))) {
                bi.gpu_watchdog_ms = !stricmp(v, "off") ? 0xFFFFFFFFul : (unsigned long)atol(v);   /* (M8) */
            } else if (!stricmp(k, "card")) {   /* card = auto | BB:DD.F: the card GLOS starts (N4; the kernel's
                                                   pcicard.c places its ranges before any driver looks at it) */
                unsigned pb, pd, pf;
                if (!stricmp(v, "auto"))
                    bi.display_card = 0;
                else if (strlen(v) == 7 && sscanf(v, "%2x:%2x.%1x", &pb, &pd, &pf) == 3 && pd < 32 && pf < 8)
                    bi.display_card = BI_CARD_SET | (unsigned long)pb << 8 | pd << 3 | pf;
                else
                    say("GLOS-WARN cfg-key section=display key=card");
            } else if (!stricmp(k, "mode") || !stricmp(k, "accel") || !stricmp(k, "gpu_watchdog")) {
                say("GLOS-WARN cfg-key section=display key=%s", k);
            }                                   /* (font_smoothing, M10: the programs', checked above) */
            continue;
        }
        if (in_sound) {                         /* (M8) mixer = on | off: GLOS drives the SB16 and mixes the apps'
                                                   sound; rate = 11025 | 22050 | 44100; blaster = A220 I5 D1 H5 */
            if (!stricmp(k, "mixer") && (!stricmp(v, "on") || !stricmp(v, "off")))
                bi.sound_flags = !stricmp(v, "off") ? bi.sound_flags | BI_SOUND_OFF : bi.sound_flags & ~BI_SOUND_OFF;
            else if (!stricmp(k, "rate") && (atol(v) == 11025 || atol(v) == 22050 || atol(v) == 44100))
                bi.sound_rate = (unsigned long)atol(v);
            else if (!stricmp(k, "blaster") && strlen(v) < sizeof cfg_blaster)
                strcpy(cfg_blaster, v);
            else if (!stricmp(k, "mixer") || !stricmp(k, "rate") || !stricmp(k, "blaster"))
                say("GLOS-WARN cfg-key section=sound key=%s", k);
            continue;                           /* (crystal: the kernel's, crystal.c) */
        }
        if (in_cache) {                         /* enabled = on | off | verify | count; size = auto | MB (the disk
                                                   cache, docs/disk-cache.md: the block buffer is kept at start) */
            if (!stricmp(k, "enabled") && cache_word(v) >= 0)
                bi.cache_mode = (unsigned long)cache_word(v);
            else if (!stricmp(k, "size"))
                bi.cache_size_mb = !stricmp(v, "auto") ? 0 : (unsigned long)atol(v);
            else if (!stricmp(k, "driver") && (!stricmp(v, "bios") || !stricmp(v, "glos") || !stricmp(v, "glos-read")))
                bi.cache_driver = !stricmp(v, "glos") ? 1 : !stricmp(v, "glos-read") ? 2 : 0;   /* (N1c) */
            else
                say("GLOS-WARN cfg-key section=cache key=%s", k);
            continue;
        }
        if (in_devices) {                       /* off = the devices GLOS's drivers leave to DOS (the Devices page;
                                                   the kernel's devlist.c reads the words) */
            if (!stricmp(k, "off") && strlen(v) < sizeof bi.dev_off)
                strcpy(bi.dev_off, v);
            continue;
        }
        if (in_memory) {                        /* stub_page = off | auto | SEGMENT: the stub in a page of upper
                                                   memory (docs/upper-memory.md); checked by the schema above */
            if (!stricmp(k, "stub_page"))
                bi.stub_page = (unsigned long)cfg_page(v);
            else if (!stricmp(k, "ems"))        /* ems = auto | off | KB: for the kernel's EMS (emsvm.c) */
                bi.ems_kb = !stricmp(v, "off") ? BI_EMS_OFF : !stricmp(v, "auto") ? 0 : (unsigned long)atol(v);
            else
                say("GLOS-WARN cfg-key section=memory key=%s", k);
            continue;
        }
        if (in_net) {                           /* hostname = NAME: for mDNS (NAME.local) and DHCP */
            if (!stricmp(k, "hostname") && strlen(v) < sizeof bi.hostname
                && strspn(v, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") == strlen(v)
                && *v && *v != '-')
                strcpy(bi.hostname, v);
            else if (!stricmp(k, "cable")) {    /* cable = off | server COMn [BAUD] | client COMn [BAUD]: IP over
                                                   a serial cable (docs/cable.md) */
                char role[8], port[8];
                unsigned long baud = 0;
                int n = sscanf(v, "%7s %7s %lu", role, port, &baud);
                if (n >= 2 && (!stricmp(role, "server") || !stricmp(role, "client")) && !strnicmp(port, "com", 3)
                    && port[3] >= '1' && port[3] <= '4' && !port[4] && (!baud || 115200UL % baud == 0)) {
                    bi.cable_role = (role[0] | 32) == 's' ? BI_CABLE_SERVER : BI_CABLE_CLIENT;
                    bi.cable_com = (unsigned long)(port[3] - '0');
                    bi.cable_baud = baud;
                } else if (n == 2 && (!stricmp(role, "server") || !stricmp(role, "client")) && !strnicmp(port, "lpt", 3)
                           && port[3] >= '1' && port[3] <= '3' && !port[4]) {
                    bi.cable_role = (role[0] | 32) == 's' ? BI_CABLE_SERVER : BI_CABLE_CLIENT;
                    bi.cable_com = 16UL + (unsigned long)(port[3] - '0');   /* (a parallel cable: LPT1 to LPT3) */
                    bi.cable_baud = 0;
                } else if (stricmp(v, "off"))
                    say("GLOS-WARN cfg-value section=net key=cable");
            } else if (!stricmp(k, "card")) {   /* card = auto | off | usb: off, no network card is looked for (a
                                                   PC that is to be on the network by its cable link alone); usb, a
                                                   USB adapter's and no other (U10) */
                if (!stricmp(v, "off"))
                    bi.flags |= BI_F_NOCARD;
                else if (!stricmp(v, "usb"))
                    bi.flags |= BI_F_USBCARD;
            } else if (stricmp(k, "cable_share") && stricmp(k, "cable_join"))   /* (those two are the kernel's) */
                say("GLOS-WARN cfg-key section=net key=%s", k);
            continue;
        }
        if (prof) {
            if (!stricmp(k, "direct")) prof->flags = atoi(v) ? prof->flags | BI_PROF_DIRECT
                                                             : prof->flags & ~BI_PROF_DIRECT;
            else if (!stricmp(k, "memory"))     /* (none: no limit; auto, or 0: the kind's, kernel/vm/session.c) */
                prof->memory_kb = !stricmp(v, "none") ? BI_MEM_NONE : strtoul(v, NULL, 10);
            else if (!stricmp(k, "env")) profile_env(prof, v);
            /* (the rest are the kernel's and the desktop's: M9, checked against the schema above) */
            continue;
        }
        /* [shell] (command is the kernel's, cmdcom.c; console was GLOS.EXE's alone, as DOS's shell: step 7c) */
        if (!stricmp(k, "comspec")) opt_str(bi.comspec, sizeof bi.comspec, v);
        else if (!stricmp(k, "autoexec")) opt_str(bi.autoexec, sizeof bi.autoexec, v);
        else if (!stricmp(k, "envsize")) envsize = (unsigned)atoi(v);
        else if (!stricmp(k, "options"))                /* e.g. /DPMITRACE /NOVME */
            for (v = strtok(v, " \t"); v; v = strtok(NULL, " \t"))
                flag_arg(v);
    }
    fclose(f);
}

extern unsigned native_psp;
extern unsigned char native_disk;
int native_mount(void);
unsigned long native_vol_lba(void);

/* ---- the start-up menu (docs/v1/native-dos.md, the boot manager)

   A hard disk GLOS started from may hold other systems: Windows 98 on the partition before GLOS's, for one. The
   first sector's code starts GLOS's partition whichever is active (kernel/disk/mbrboot.S), so this menu is always
   passed: each other primary partition whose first sector ends 55AAh is offered with GLOS, and GLOS starts after
   five seconds if no key chooses. Another system is started as the first sector's code would have: its partition
   made the active one if it isn't (Windows and DOS give their letters by it: two bytes of the table, the rest as
   it was), its first sector at 0000:7C00h, the table at 0000:07BEh with DS:SI at its entry, the disk in DL. The
   loader lies over 7C00h itself: a few bytes of code at 8000:0000h, with the sector and the table beside them,
   do the last step. */
int native_sector(unsigned long lba, void *buf);
int native_sector_out(unsigned long lba, void *buf);
extern void __cdecl native_far8000(void);       /* (nstart.asm) */

/* 1 if the 11 bytes of a file's name as a folder has them are somewhere in a boot sector: the file it loads. */
static int loads(const unsigned char *sector, const char *name)
{
    unsigned i;

    for (i = 0; i + 11 <= 510; i++)
        if (!memcmp(sector + i, name, 11))
            return 1;
    return 0;
}

static void native_chain(unsigned char *table, unsigned entry, const unsigned char *sector)
{
    static unsigned char stub[] = {
        0xFA,                                   /* cli */
        0x31, 0xC0,                             /* xor ax, ax */
        0x8E, 0xD0,                             /* mov ss, ax */
        0xBC, 0x00, 0x7C,                       /* mov sp, 7C00h */
        0x8E, 0xC0,                             /* mov es, ax */
        0x0E, 0x1F,                             /* push cs; pop ds */
        0xFC,                                   /* cld */
        0xBE, 0x00, 0x01,                       /* mov si, 0100h: the sector */
        0xBF, 0x00, 0x7C,                       /* mov di, 7C00h */
        0xB9, 0x00, 0x01,                       /* mov cx, 256 */
        0xF3, 0xA5,                             /* rep movsw */
        0xBE, 0x00, 0x03,                       /* mov si, 0300h: the table */
        0xBF, 0xBE, 0x07,                       /* mov di, 07BEh */
        0xB9, 0x20, 0x00,                       /* mov cx, 32 */
        0xF3, 0xA5,                             /* rep movsw */
        0x8E, 0xD8,                             /* mov ds, ax */
        0xBE, 0xBE, 0x07,                       /* mov si, 07BEh + 16 * entry (set below) */
        0x89, 0xF5,                             /* mov bp, si */
        0xB2, 0x80,                             /* mov dl, the disk (set below) */
        0xFB,                                   /* sti */
        0xEA, 0x00, 0x7C, 0x00, 0x00            /* jmp 0000:7C00h */
    };
    unsigned char __far *to = (unsigned char __far *)MK_FP(0x8000, 0);
    unsigned at = 0x07BE + 16 * entry;

    stub[38] = (unsigned char)at, stub[39] = (unsigned char)(at >> 8);
    stub[43] = native_disk;
    _fmemcpy(to, stub, sizeof stub);
    _fmemcpy(to + 0x100, sector, 512);
    _fmemcpy(to + 0x300, table, 64);
    native_far8000();
}

/* The system a volume's boot sector starts, by the sector's own words. */
static const char *system_name(const unsigned char *bs)
{
    return !memcmp(bs + 3, "MSWIN4", 6) ? "Windows 95/98"
           : !memcmp(bs + 3, "MSDOS", 5) || !memcmp(bs + 3, "IBM ", 4) ? "MS-DOS"
           : !memcmp(bs + 3, "FRDOS", 5) || !memcmp(bs + 3, "FreeDOS", 7) || loads(bs, "KERNEL  SYS") ? "FreeDOS"
           : loads(bs, "GLOSLDR SYS") ? "GLOS (another)"
           : !memcmp(bs + 3, "NTFS", 4) ? "Windows NT" : "another system";
}

/* A sector of one of the BIOS's hard disks (ctx: its bi_disk), for the volumes' letters: by the LBA call where
   the BIOS has it for that disk, else by cylinder, head and sector. */
static int disk_sector(void *ctx, unsigned long lba, unsigned char *sector)
{
    static struct { unsigned char size, zero; unsigned n, off, seg; unsigned long lo, hi; } dap;
    struct bi_disk *d = ctx;
    union REGS r;
    struct SREGS sr;
    int tries;

    for (tries = 0; tries < 3; tries++) {
        segread(&sr);
        memset(&r, 0, sizeof r);
        if (d->flags & BI_DISK_EDD) {
            dap.size = 16, dap.zero = 0, dap.n = 1, dap.off = (unsigned)sector, dap.seg = sr.ds;
            dap.lo = lba, dap.hi = 0;
            r.h.ah = 0x42;
            r.x.si = (unsigned)&dap;
        } else {
            unsigned long track = d->heads * d->spt, c, t;

            if (!track || (c = lba / track) > 1023)
                return -1;
            t = lba % track;
            r.x.ax = 0x0201;
            r.h.ch = (unsigned char)c;
            r.h.cl = (unsigned char)(((c >> 2) & 0xC0) | (t % d->spt + 1));
            r.h.dh = (unsigned char)(t / d->spt);
            sr.es = sr.ds;
            r.x.bx = (unsigned)sector;
        }
        r.h.dl = (unsigned char)d->dl;
        int86x(0x13, &r, &r, &sr);
        if (!r.x.cflag)
            return 0;
        memset(&r, 0, sizeof r);
        r.h.dl = (unsigned char)d->dl;
        int86(0x13, &r, &r);
    }
    return -1;
}

/* The drives of a native start (bootinfo's vols): every FAT volume of the BIOS's hard disks, lettered in
   MS-DOS's order (kernel/disk/letters.c), a DOS's or a Windows's own volume told by its boot sector. The letter
   of the volume GLOS started from: a floppy's (or a USB stick's that the BIOS starts as one) is A:. */
static char native_letters(void)
{
    static struct let_vol v[BI_VOLS];
    static unsigned char bs[512];
    int n = 0, i, own = -1;

    disks_probe();
    for (i = 0; i < (int)bi.n_disks; i++)
        n = let_scan((unsigned)i, (bi.disks[i].flags & BI_DISK_PARAMS) && !bi.disks[i].sectors_hi ? bi.disks[i].sectors_lo : 0,
                     disk_sector, &bi.disks[i], v, n, BI_VOLS);
    for (i = 0; i < n; i++) {
        struct bi_disk *d = &bi.disks[v[i].disk];

        if (d->dl == native_disk && v[i].start == native_vol_lba())
            v[i].own = 1, own = i;
        else if (disk_sector(d, v[i].start, bs) == 0 && bs[510] == 0x55 && bs[511] == 0xAA
                 && (!memcmp(system_name(bs), "Windows 9", 9) || !memcmp(system_name(bs), "MS-DOS", 6)
                     || !memcmp(system_name(bs), "FreeDOS", 7)))
            v[i].dos = 1;
    }
    let_assign(v, n, 2);
    bi.n_vols = (unsigned long)n;
    {
        /* The floppy drives the BIOS has (INT 11h's equipment word), as A: and B:: each a removable volume the
           kernel looks at when it is used, but the one GLOS started from, which is its own. */
        union REGS e;
        unsigned k, drives;

        int86(0x11, &e, &e);
        drives = (e.x.ax & 1) ? ((e.x.ax >> 6) & 3) + 1 : 0;
        for (k = 0; k < drives && k < 2 && bi.n_vols < BI_VOLS; k++) {
            struct bi_vol *f = &bi.vols[bi.n_vols];

            if (native_disk == k)
                continue;
            memset(f, 0, sizeof *f);
            f->dl = k, f->letter = k, f->flags = BI_VOL_REMOVABLE;
            bi.n_vols++;
            say("GLOS-BOOT volume %c: dl=%02x removable", 'A' + k, k);
        }
    }
    for (i = 0; i < n; i++) {
        bi.vols[i].dl = bi.disks[v[i].disk].dl;
        bi.vols[i].letter = v[i].letter < 0 ? 0xFFFFFFFFUL : (unsigned long)v[i].letter;
        bi.vols[i].type = v[i].type;
        bi.vols[i].flags = (v[i].own ? BI_VOL_OWN : 0) | (v[i].dos ? BI_VOL_DOS : 0) | (v[i].active ? BI_VOL_ACTIVE : 0)
                           | (v[i].kind == LET_LOGICAL ? BI_VOL_LOGICAL : 0);
        bi.vols[i].start = v[i].start;
        bi.vols[i].sectors = v[i].sectors;
        say("GLOS-BOOT volume %c: dl=%02lx start=%lu sectors=%lu type=%02x%s%s%s", v[i].letter < 0 ? '-' : 'A' + v[i].letter,
            bi.vols[i].dl, v[i].start, v[i].sectors, v[i].type, v[i].own ? " own" : "", v[i].dos ? " dos" : "",
            v[i].active ? " active" : "");
    }
    if (own >= 0 && v[own].letter >= 0)
        return (char)('A' + v[own].letter);
    if (native_disk < 0x80)
        return (char)('A' + (native_disk & 1));
    /* (a hard disk's volume that its table doesn't show as a FAT one, or one too many: the letter after the
       last given) */
    for (i = 0, own = 2; i < n; i++)
        if (v[i].letter >= own)
            own = v[i].letter + 1;
    return (char)('A' + (own > 25 ? 25 : own));
}

/* GLOS.CFG's [boot] (the schema's: sdk/config/cfg.c, checked by cfg_check): the start-up menu's default (glos,
   dos: the first other system the menu lists, partition N: the one on that primary partition), how long it waits
   (seconds, or off: until a key) and the names it shows. Read before the menu, from GLOS.CFG beside GLOS's files
   (the command line's folder): the rest of GLOS.CFG is read after it, by read_cfg. */
static int boot_kind = 'g', boot_part, boot_timeout = 5;
static char boot_dir[128];                      /* GLOS's folder, with its backslash ("C:\\GLOS\\") */
static char boot_glos_name[32], boot_dos_name[32];

static void read_boot(const char *self)
{
    char line[160], path[128], why[64], *k, *v, *e;
    const char *slash = strrchr(self, '\\');
    const struct cfg_key *ck;
    int in_boot = 0, in_net = 0;
    FILE *f;

    if (!slash || (size_t)(slash - self) + 10 > sizeof path)
        return;
    memcpy(path, self, (size_t)(slash - self + 1));
    path[slash - self + 1] = 0;
    strcpy(boot_dir, path);
    strcpy(path + (slash - self + 1), "GLOS.CFG");
    if (!(f = fopen(path, "r")))
        return;
    while (fgets(line, sizeof line, f)) {
        for (k = line; *k == ' ' || *k == '\t'; k++) ;
        if (*k == '[') {
            in_boot = !strnicmp(k, "[boot]", 6);
            in_net = !strnicmp(k, "[net]", 5);
            continue;
        }
        if (in_net && !strnicmp(k, "cable", 5) && (v = strchr(k, '=')) != NULL) {
            char role[8], port[8];             /* (the cable link's port: the console goes to COM2 if it is COM1;
                                                   read_cfg reads the setting itself, later) */
            if (sscanf(v + 1, "%7s %7s", role, port) == 2 && !stricmp(port, "com1"))
                con_base = 0x2F8;
            continue;
        }
        if (!in_boot || *k == ';' || *k == '#' || !(v = strchr(k, '=')))
            continue;
        for (e = v; e > k && (e[-1] == ' ' || e[-1] == '\t'); e--) ;
        *e = 0;
        for (v++; *v == ' ' || *v == '\t'; v++) ;
        for (e = v + strlen(v); e > v && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' '); e--) ;
        *e = 0;
        if (!(ck = cfg_find("boot", k)) || cfg_check(ck, v, why, sizeof why) != 0) {
            say("GLOS-WARN cfg-key section=boot key=%s%s%s", k, ck ? " why=" : "", ck ? why : "");
            continue;
        }
        if (!stricmp(k, "default")) {
            boot_kind = (v[0] | 32) == 'p' ? 'p' : (v[0] | 32) == 'd' ? 'd' : 'g';
            boot_part = boot_kind == 'p' ? atoi(v + 9) : 0;
        } else if (!stricmp(k, "timeout")) {
            boot_timeout = !stricmp(v, "off") ? -1 : atoi(v);
        } else if (!stricmp(k, "glos_name")) {
            strncpy(boot_glos_name, v, sizeof boot_glos_name - 1);
        } else if (!stricmp(k, "dos_name")) {
            strncpy(boot_dos_name, v, sizeof boot_dos_name - 1);
        }
    }
    fclose(f);
    if (con_base != 0x3F8) {                    /* (COM2 as COM1 is: 115,200 8N1, its FIFO) */
        outp(con_base + 3, 0x80); outp(con_base, 1); outp(con_base + 1, 0); outp(con_base + 3, 0x03);
        outp(con_base + 2, 0xC7); outp(con_base + 4, 0x03);
    }
    say("GLOS-BOOT cfg default=%c%d timeout=%d glos_name=%s dos_name=%s console=COM%u", boot_kind, boot_part,
        boot_timeout, boot_glos_name, boot_dos_name, con_base == 0x3F8 ? 1 : 2);
}

int native_file_sector(const char *path, unsigned long *lba);
int native_sector(unsigned long lba, void *buf);
int native_sector_out(unsigned long lba, void *buf);

/* BOOTNEXT in GLOS's folder (ECHO glos safe > C:\GLOS\BOOTNEXT, from GLOS's shell, over SSH, or DOS's: its first
   line "glos [OPTION]", "dos" or "partition N", OPTION one of F8's: normal, safe, safe-text, text, verbose, dashboard, desktop, or console, F8's text): this
   start's choice, once, as GRUB's grub-reboot is. Read, then marked used in place ('-' over its first byte: the one
   sector written, no FAT or folder), so that a start that goes wrong is followed by the usual one. The menu's count
   is 0 for it: what it names starts at once. */
/* A kernel's file name in GLOS's folder, there: 1. */
static int kernel_there(const char *name)
{
    char path[160];
    FILE *f;
    if (strlen(name) > 12 || !strchr(name, '.') || strchr(name, '\\') || strchr(name, ':'))
        return 0;
    sprintf(path, "%s%s", boot_dir, name);
    if (!(f = fopen(path, "rb")))
        return 0;
    fclose(f);
    return 1;
}

static int kernel_once;                         /* (BOOTNEXT named this start's kernel: the start count left be) */

static void read_next(void)
{
    static unsigned char s[513], raw[512];
    char path[140], w[16], o[16], k[16];
    unsigned long lba;
    int n, part = 0, i;
    FILE *f;

    if (!boot_dir[0])
        return;
    sprintf(path, "%sBOOTNEXT", boot_dir);
    if (!(f = fopen(path, "rb")))
        return;
    n = (int)fread(s, 1, 512, f);
    fclose(f);
    if (n < 1 || s[0] == '-' || native_file_sector(path, &lba) != 0 || native_sector(lba, raw) != 0)
        return;
    s[n] = 0;
    w[0] = o[0] = k[0] = 0;
    sscanf((char *)s, "%15s %15s %15s", w, o, k);
    if (o[0] && strchr(o, '.') && !k[0])        /* ("glos GLOSK.NEW": a kernel with no option) */
        strcpy(k, o), o[0] = 0;
    if (!stricmp(w, "glos"))
        boot_kind = 'g';
    else if (!stricmp(w, "dos"))
        boot_kind = 'd';
    else if (!stricmp(w, "partition") && (part = atoi(o)) >= 1 && part <= 4)
        boot_kind = 'p', boot_part = part, o[0] = 0;
    else {
        log_line("GLOS-BOOT next=? (not glos, dos or partition N): left as it is");
        return;
    }
    for (i = 0; o[0] && i < OPT_N; i++)
        if (!stricmp(o, opt_word[i]))
            boot_opt = i;
    if (o[0] && !stricmp(o, "console"))         /* (D1: the console this time, F8's text) */
        boot_opt = OPT_TEXT;
    /* (the native rescue, 2026-12-09: "glos [OPTION] KERNEL", a kernel in GLOS's folder tried once; if it never
       comes up, the start after a power cycle is the usual kernel's again) */
    if (k[0] && boot_kind == 'g') {
        strupr(k);
        if (kernel_there(k))
            strcpy(kname, k), kernel_once = 1;
        else
            log_line("GLOS-BOOT next kernel=%s: not in %s, the usual one instead", k, boot_dir);
    }
    boot_timeout = 0;
    raw[0] = '-';                               /* (used: the next start is the usual one) */
    log_line("GLOS-BOOT next=%s%s%s%s%s used=%s", w, o[0] ? " " : "", o, kernel_once ? " kernel=" : "",
             kernel_once ? kname : "", native_sector_out(lba, raw) == 0 ? "yes" : "no");
}

/* The start count (the native rescue, 2026-12-09; ROSS's rule: the loader writes no FAT, folder or new cluster): STARTS
   in GLOS's folder, one sector the kernel makes beforehand ("GLOS-STARTS count=N"), counts the usual kernel's starts
   since one last ran two minutes (the kernel sets it back to 0 then). Before this start: two that never got there,
   and GLOSK.PRV is in the folder: this start is GLOSK.PRV's, said, and it stays so (the kernel leaves the count be)
   until `glos boot usual`. The count overwritten in place, its one sector. With no STARTS: no count, no fallback. */
/* The start count as the last start left it (read_starts writes it on later): -1 none. */
static int starts_peek(void)
{
    static unsigned char raw[512];
    char path[140], *p;
    unsigned long lba;

    if (!boot_dir[0])
        return -1;
    sprintf(path, "%sSTARTS", boot_dir);
    if (native_file_sector(path, &lba) != 0 || native_sector(lba, raw) != 0)
        return -1;
    raw[511] = 0;
    if (strncmp((char *)raw, "GLOS-STARTS ", 12) || !(p = strstr((char *)raw, "count=")))
        return -1;
    return atoi(p + 6);
}

static void read_starts(void)
{
    static unsigned char raw[512];
    char path[140], *p;
    unsigned long lba;
    unsigned count;

    if (!boot_dir[0] || kernel_once || boot_kind != 'g')
        return;
    sprintf(path, "%sSTARTS", boot_dir);
    if (native_file_sector(path, &lba) != 0 || native_sector(lba, raw) != 0)
        return;
    raw[511] = 0;
    if (strncmp((char *)raw, "GLOS-STARTS ", 12) || !(p = strstr((char *)raw, "count=")))
        return;
    count = (unsigned)atoi(p + 6);
    if (count >= 2 && kernel_there("GLOSK.PRV")) {
        strcpy(kname, "GLOSK.PRV");
        log_line("GLOS-BOOT fallback kernel=GLOSK.PRV starts=%u: the usual kernel's last two never came up", count);
    }
    memset(raw, ' ', 510);
    raw[510] = '\r', raw[511] = '\n';
    sprintf((char *)raw, "GLOS-STARTS count=%u", count < 99 ? count + 1 : 99);
    raw[strlen((char *)raw)] = ' ';
    if (native_sector_out(lba, raw) != 0)
        log_line("GLOS-BOOT starts: not written");
}

/* ---- the menu's screen (the owner's choice, 2026-12-01: GLOS's own look, EDIT's colours): 80 x 25 text written
   into the card's memory at B800h, a blue desktop, a cyan bar at the top, a grey dialog with a shadow listing the
   systems, the chosen one a black bar, the seconds left and a bar that shrinks with them, the keys at the bottom. */
#define MENU_W 58u                              /* the dialog's width, its borders in it */
#define COUNT_W 20u                             /* the count's bar */
#define COUNT_SECS(left) (((left) * 10 + 181) / 182)    /* (18.2 ticks a second, rounded up) */
#define COUNT_FULL(left, total) ((total) ? ((left) * COUNT_W + (total) - 1) / (total) : 0)
enum { A_DESK = 0x17, A_TOP = 0x30, A_DLG = 0x70, A_SEL = 0x0F, A_KEYS = 0x70, A_SHADE = 0x08 };

static void cell(unsigned x, unsigned y, unsigned char ch, unsigned char at)
{
    ((unsigned short __far *)MK_FP(0xB800, 0))[y * 80 + x] = (unsigned short)((unsigned)at << 8 | ch);
}

static void fill(unsigned x, unsigned y, unsigned w, unsigned h, unsigned char ch, unsigned char at)
{
    unsigned i, j;

    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            cell(x + i, y + j, ch, at);
}

/* s at (x, y), cut or filled with spaces to w cells. */
static void text(unsigned x, unsigned y, const char *s, unsigned char at, unsigned w)
{
    unsigned i;

    for (i = 0; i < w; i++)
        cell(x + i, y, *s ? (unsigned char)*s++ : ' ', at);
}

/* A shadow, as EDIT's dialogs have one: the cells' characters kept, dark grey on black. */
static void shade(unsigned x, unsigned y, unsigned w, unsigned h)
{
    unsigned short __far *v = (unsigned short __far *)MK_FP(0xB800, 0);
    unsigned i, j;

    for (j = y; j < y + h && j < 25; j++)
        for (i = x; i < x + w && i < 80; i++)
            v[j * 80 + i] = (unsigned short)((v[j * 80 + i] & 0xFF) | A_SHADE << 8);
}

static void video_mode3(int cursor)
{
    union REGS r;

    r.x.ax = 0x0003;                            /* (80 x 25 text, the screen cleared, the cursor as it starts) */
    int86(0x10, &r, &r);
    if (!cursor) {
        r.h.ah = 0x01, r.x.cx = 0x2000;         /* (no cursor) */
        int86(0x10, &r, &r);
    }
}

/* The screen behind a dialog: the cyan bar at the top (GLOS's name, "Start-up"), the blue desktop, the keys in the
   grey strip at the bottom. */
static void menu_frame(const char *gname, const char *keys)
{
    fill(0, 0, 80, 1, ' ', A_TOP);
    text(1, 0, gname, A_TOP, 30);
    text(80 - 1 - 8, 0, "Start-up", A_TOP, 8);
    fill(0, 1, 80, 23, ' ', A_DESK);
    fill(0, 24, 80, 1, ' ', A_KEYS);
    text(0, 24, keys, A_KEYS, 80);
}

/* A grey dialog w x h at (x0, y0), its title in the top border, EDIT's shadow beside and under it. */
static void menu_dialog(unsigned x0, unsigned y0, unsigned w, unsigned h, const char *title)
{
    unsigned i, n = (unsigned)strlen(title);

    shade(x0 + 2, y0 + 1, w, h);                /* (drawn first, under the dialog: only its edge shows) */
    fill(x0, y0, w, h, ' ', A_DLG);
    cell(x0, y0, 0xDA, A_DLG), cell(x0 + w - 1, y0, 0xBF, A_DLG);
    cell(x0, y0 + h - 1, 0xC0, A_DLG), cell(x0 + w - 1, y0 + h - 1, 0xD9, A_DLG);
    for (i = 1; i < w - 1; i++)
        cell(x0 + i, y0, 0xC4, A_DLG), cell(x0 + i, y0 + h - 1, 0xC4, A_DLG);
    for (i = 1; i < h - 1; i++)
        cell(x0, y0 + i, 0xB3, A_DLG), cell(x0 + w - 1, y0 + i, 0xB3, A_DLG);
    i = x0 + (w - n - 2) / 2;                   /* (" title ", centred in the top border) */
    cell(i, y0, ' ', A_DLG);
    text(i + 1, y0, title, A_DLG, n);
    cell(i + 1 + n, y0, ' ', A_DLG);
}

/* The CMOS clock's seconds (0-59), read when no update is in progress. */
static unsigned rtc_seconds(void)
{
    unsigned v, n;

    for (n = 0; n < 2000; n++) {                /* (register A's bit 7: an update under way) */
        outp(0x70, 0x0A);
        if (!(inp(0x71) & 0x80))
            break;
    }
    outp(0x70, 0x0B);
    n = inp(0x71);
    outp(0x70, 0x00);
    v = inp(0x71);
    return (n & 0x04) ? v % 60 : ((v >> 4) * 10 + (v & 15)) % 60;     /* (BCD unless register B says binary) */
}

/* COM1 as the loader's console too (the native rescue, the owner's choice of 2026-12-09: the PC's own serial port,
   no driver): a terminal on a null-modem cable sees the menu's lines (the log is COM1's already) and types its keys.
   A byte as a key: Enter, Esc, a digit, ESC [ A / B (an xterm's arrows) as the keyboard's; 0 if none waits. */
static int con_here(void) { return inp(con_base + 5) != 0xFF; }

static unsigned con_dropped, con_lsr;          /* (bytes dropped for a line error, the last such status: said when the
                                                   options time out) */

static int con_byte(unsigned wait_ticks)
{
    unsigned long __far *ticks = (unsigned long __far *)MK_FP(0x40, 0x6C), t0 = *ticks;
    do {
        unsigned char lsr = (unsigned char)inp(con_base + 5);
        if (lsr & 0x01) {
            unsigned char c = (unsigned char)inp(con_base);
            if (!(lsr & 0x1C))                  /* (a byte with a break, framing or parity error dropped: a serial
                                                   mouse's 1,200 baud is breaks and bad frames at 115,200; an
                                                   overrun, bit 1, is an earlier byte's loss, not this one's) */
                return c;
            con_dropped++, con_lsr = lsr;
        }
    } while (*ticks - t0 < wait_ticks);
    return -1;
}

static unsigned con_key(void)
{
    int c;
    if (!con_here() || (c = con_byte(0)) <= 0)     /* (NUL too: a mouse's, a line's noise) */
        return 0;
    if (c == '\r' || c == '\n')
        return 0x1C0D;
    if (c == 0x1B) {                            /* (an arrow's ESC [ A, or Esc alone) */
        if (con_byte(2) != '[')
            return 0x011B;
        c = con_byte(2);
        return c == 'A' ? 0x4800 : c == 'B' ? 0x5000 : 0xFFFF;
    }
    return (unsigned)c;
}

/* The keyboard: the BIOS's next key (AX of INT 16h 00h), else COM1's; 0 if none waits. */
static unsigned menu_key(void)
{
    union REGS r;

    if (*(unsigned __far *)MK_FP(0x40, 0x1A) == *(unsigned __far *)MK_FP(0x40, 0x1C))
        return con_key();                      /* (the BIOS's keyboard buffer: empty) */
    r.h.ah = 0x00;
    int86(0x16, &r, &r);
    return r.x.ax ? r.x.ax : 0xFFFF;
}

/* F8's dialog, "Start GLOS how?" (the owner's entries, 2026-12-01): the option chosen (OPT_*), or -1 (Esc: back). */
static int con_hot;                            /* (the menu opened from COM1: its dialog gives up after 30 s) */

/* ---- a kernel received over the console's port (the native rescue's last way in, when no kernel on the disk
   starts: F8's options, R): XMODEM (loader/xmrecv.c) into GLOSK.RCV, a file GLOS makes beforehand
   (kernel/core/starts.c: the loader allocates nothing), its sectors written in place; read back and its header's sum
   checked; then GLOSK.RCV starts this once, as BOOTNEXT's kernel would. */
int native_walk_open(const char *path, unsigned long *size);
int native_walk_next(unsigned long *lba);

static unsigned char rx_sec[512];
static unsigned rx_fill;

static int rx_flush(void)
{
    unsigned long lba;
    if (!rx_fill)
        return 0;
    if (rx_fill < 512)
        memset(rx_sec + rx_fill, 0, 512 - rx_fill);
    rx_fill = 0;
    return native_walk_next(&lba) == 0 && native_sector_out(lba, rx_sec) == 0 ? 0 : -1;
}

static int rx_data(void *ctx, unsigned long at, const unsigned char *d, unsigned n)
{
    (void)ctx, (void)at;
    while (n) {
        unsigned k = 512 - rx_fill < n ? 512 - rx_fill : n;
        memcpy(rx_sec + rx_fill, d, k);
        rx_fill += k, d += k, n -= k;
        if (rx_fill == 512 && rx_flush() != 0)
            return -1;
    }
    return 0;
}

static int rx_get(void *ctx, unsigned ticks) { (void)ctx; return con_byte(ticks); }
static void rx_put(void *ctx, unsigned char c) { (void)ctx; con_put(c); }

/* GLOSK.RCV read back: a GLOS kernel no longer than what came, its sum (KERNEL_SUM) right. 0, or -1 and why. */
static int rx_check(const char *path, unsigned long got, unsigned long *fsize, const char **why)
{
    static unsigned char sec[512];
    unsigned long size, lba, at, sa = 1, sb = 0, magic, want;
    unsigned i, to;

    if (native_walk_open(path, &size) != 0 || native_walk_next(&lba) != 0 || native_sector(lba, sec) != 0)
        return *why = "GLOSK.RCV couldn't be read back", -1;
    magic = *(unsigned long *)sec;
    *fsize = *(unsigned long *)(sec + 8);
    if (magic != KERNEL_MAGIC && magic != KERNEL_PACKED && magic != KERNEL_PACKED_X)
        return *why = "what came isn't a GLOS kernel", -1;
    if (*fsize < 24 || *fsize > got)
        return *why = "what came is shorter than its header says", -1;
    if (magic != KERNEL_MAGIC || *(unsigned long *)(sec + 16) != KERNEL_SUM)
        return 0;                               /* (a packed one: its own sum is checked as it loads) */
    want = *(unsigned long *)(sec + 20);
    for (at = 0; at < *fsize; at += 512) {
        if (at && (native_walk_next(&lba) != 0 || native_sector(lba, sec) != 0))
            return *why = "GLOSK.RCV couldn't be read back", -1;
        to = *fsize - at < 512 ? (unsigned)(*fsize - at) : 512;
        for (i = at ? 0 : 24; i < to; i++) {
            sa += sec[i];
            sb += sa;
        }
        sa %= 65521UL;
        sb %= 65521UL;
    }
    if (((sb << 16) | sa) != want)
        return *why = "its sum is wrong: damaged on the way", -1;
    return 0;
}

/* R in F8's options: 1 if GLOSK.RCV came and is the kernel this start, else 0. Its lines on the dialog's row y. */
static int rx_kernel(unsigned x, unsigned y, unsigned w)
{
    struct xm_io io;
    char path[140], msg[100];
    unsigned long room, fsize;
    unsigned com = con_base == 0x3F8 ? 1 : 2;
    const char *why = "";
    long r;

    sprintf(path, "%sGLOSK.RCV", boot_dir);
    if (!con_here()) {
        sprintf(msg, "No serial port at COM%u to receive on.", com);
        text(x, y, msg, A_DLG, w);
        log_line("GLOS-BOOT receive failed=no-port");
        return 0;
    }
    if (!boot_dir[0] || native_walk_open(path, &room) != 0) {
        text(x, y, "No GLOSK.RCV in GLOS's folder to receive into (GLOS makes it as it starts).", A_DLG, w);
        log_line("GLOS-BOOT receive failed=no-rcv");
        return 0;
    }
    sprintf(msg, "Send the kernel by XMODEM on COM%u, 115,200 8N1 (up to %lu KB)...", com, room >> 10);
    text(x, y, msg, A_DLG, w);
    log_line("GLOS-BOOT receive port=COM%u room=%lu: send the kernel by XMODEM now (60 s)", com, room);
    memset(&io, 0, sizeof io);
    io.get = rx_get, io.put = rx_put, io.data = rx_data, io.room = room, io.tries = 20;
    rx_fill = 0;
    con_quiet = 1;
    r = xm_receive(&io);
    if (r >= 0 && rx_flush() != 0)
        r = XM_WRITE;
    while (con_byte(19) >= 0) ;                 /* (the sender's last bytes: a second's quiet) */
    con_quiet = 0;
    if (r < 0 || rx_check(path, (unsigned long)r, &fsize, &why) != 0) {
        sprintf(msg, "Nothing started from it: %s.", r < 0 ? xm_why(r) : why);
        text(x, y, msg, A_DLG, w);
        log_line("GLOS-BOOT receive failed=%s", r < 0 ? xm_why(r) : why);
        return 0;
    }
    strcpy(kname, "GLOSK.RCV");
    kernel_once = 1;                            /* (the start count left be, as for BOOTNEXT's kernel) */
    sprintf(msg, "GLOSK.RCV came (%lu bytes, sum good): it starts this once. How?", fsize);
    text(x, y, msg, A_DLG, w);
    log_line("GLOS-BOOT receive kernel=GLOSK.RCV bytes=%lu: choose how it starts", fsize);
    return 1;
}

static int native_options(const char *gname)
{
    static const char *const item[OPT_N] = { "Normal start", "Safe start", "Safe start, console only",
                                             "Text console only", "Show every step", "Dashboard this time",
                                             "Desktop this time" };
    static const char *const about[OPT_N] = {
        "GLOS as GLOS.CFG says.",
        "GLOS's own drivers set aside: disks by the BIOS, no cache, the card by its BIOS.",
        "As a safe start, and no desktop: GLOS's prompt on this screen.",
        "No desktop this time: GLOS's prompt on this screen.",
        "The kernel's start-up log on this screen, to see where it stops.",
        "The games dashboard as the shell this time, whatever GLOS.CFG says.",
        "The desktop this time, whatever GLOS.CFG says (from a dashboard or a console)." };
    unsigned x0 = 6, w = 68, h = OPT_N + 6, y0 = (25 - h) / 2, i, key;
    int sel = 0, was = -1;

    unsigned long __far *ticks = (unsigned long __far *)MK_FP(0x40, 0x6C), t0 = *ticks;

    menu_frame(gname, " \x18\x19 Choose   Enter Start   1-7 That one   R Receive a kernel   Esc Back");
    menu_dialog(x0, y0, w, h, "Start GLOS how?");
    log_line("GLOS-BOOT options shown");
    for (i = 0; i < OPT_N; i++)                 /* (for a terminal on COM1, which sees no screen) */
        log_line("  %u  %s: %s", i + 1, item[i], about[i]);
    log_line("  R  Receive a kernel by XMODEM on COM%u, to start once", con_base == 0x3F8 ? 1 : 2);
    log_line("Press 1 to %u (Enter: %s; Esc: back)%s", OPT_N, item[0], con_hot ? ", or the normal start in 30 s" : "");
    for (;;) {
        if (con_hot && *ticks - t0 > 30u * 182u / 10u) {     /* (opened from COM1: a stray byte on the line
                                                   never holds an unattended PC at this dialog) */
            log_line("GLOS-BOOT options timeout: normal dropped=%u lsr=%02x", con_dropped, con_lsr);
            sel = 0;
            break;
        }
        if (sel != was) {
            for (i = 0; i < OPT_N; i++) {
                char row[40];

                sprintf(row, " %u  %s", i + 1, item[i]);
                text(x0 + 2, y0 + 2 + i, row, (int)i == sel ? A_SEL : A_DLG, w - 4);
            }
            text(x0 + 2, y0 + h - 3, about[sel], A_DLG, w - 4);
            was = sel;
        }
        if (!(key = menu_key()))
            continue;
        if ((key & 0xFF) == '\r')
            break;
        if ((key & 0xFF) == 'r' || (key & 0xFF) == 'R') {
            if (rx_kernel(x0 + 2, y0 + h - 2, w - 4))
                log_line("Press 1 to %u (Enter: %s)%s", OPT_N, item[0], con_hot ? ", or the normal start in 30 s" : "");
            t0 = *ticks;                        /* (the 30 s again from here) */
            continue;
        }
        if ((key & 0xFF) == 0x1B) {
            log_line("GLOS-BOOT options back");
            return -1;
        }
        if ((key & 0xFF) >= '1' && (key & 0xFF) < '1' + OPT_N) {
            sel = (int)(key & 0xFF) - '1';
            break;
        }
        if ((key & 0xFF) == 0 || (key & 0xFF) == 0xE0) {
            if ((key >> 8) == 0x48 && sel > 0)
                sel--;
            else if ((key >> 8) == 0x50 && sel < OPT_N - 1)
                sel++;
            else if ((key >> 8) == 0x47 || (key >> 8) == 0x49)
                sel = 0;
            else if ((key >> 8) == 0x4F || (key >> 8) == 0x51)
                sel = OPT_N - 1;
        }
    }
    log_line("GLOS-BOOT options chosen=%s", opt_word[sel]);
    return sel;
}

/* F8 tapped while the PC started (in the BIOS's keyboard buffer: taken out), or Shift held now: 1. No wait. */
static int boot_hotkey(void)
{
    unsigned head = *(unsigned __far *)MK_FP(0x40, 0x1A), tail = *(unsigned __far *)MK_FP(0x40, 0x1C), at, f8 = 0;
    unsigned start = *(unsigned __far *)MK_FP(0x40, 0x80), end = *(unsigned __far *)MK_FP(0x40, 0x82);

    unsigned n;

    if (start < 0x1E || end <= start || end > 0x100 || ((end - start) & 1))
        start = 0x1E, end = 0x3E;               /* (the BIOS's own buffer where 0040:0080h says nothing sound) */
    /* (head and tail checked, the walk bounded: after native GLOS's own restart the BIOS data's keyboard pointers
       were not a cold start's, and a walk from a head it could never step to the tail from never ended: the P3,
       2026-12-01, which hung here before its menu) */
    if (head < start || head >= end || tail < start || tail >= end || ((head - start) & 1) || ((tail - start) & 1))
        return *(unsigned char __far *)MK_FP(0x40, 0x17) & 0x03;
    for (at = head, n = 0; at != tail && n < (end - start) / 2; at = at + 2 >= end ? start : at + 2, n++)
        if (*(unsigned __far *)MK_FP(0x40, at) == 0x4200)
            f8 = 1;
    if (f8)
        *(unsigned __far *)MK_FP(0x40, 0x1A) = tail;    /* (the keys tapped then: not the menu's) */
    if (!f8 && con_here() && (inp(con_base + 5) & 0x01)) {   /* (a key on the console's terminal as GLOS started:
                                                   its options; a printable one, or Enter or Esc, not a mouse's) */
        int c, keyed = 0;
        while ((c = con_byte(1)) >= 0)
            keyed |= (c >= 0x20 && c < 0x7F) || c == '\r' || c == 0x1B;
        f8 = con_hot = keyed;
    }
    return f8 || (*(unsigned char __far *)MK_FP(0x40, 0x17) & 0x03);
}

/* The count's line: what starts and when, with the bar (left of total ticks), or, the count stopped or off, what
   Enter does. */
static void menu_count(unsigned x, unsigned y, const char *what, unsigned long left, unsigned long total, int counting)
{
    char b[64];
    unsigned i, full;

    if (!counting) {
        text(x, y, "Enter starts the highlighted system.", A_DLG, MENU_W - 4);
        return;
    }
    sprintf(b, "%.24s starts in %lu s", what, COUNT_SECS(left));
    text(x, y, b, A_DLG, MENU_W - 4 - COUNT_W - 1);
    full = (unsigned)COUNT_FULL(left, total);
    for (i = 0; i < COUNT_W; i++)
        cell(x + MENU_W - 4 - COUNT_W + i, y, i < full ? 0xB2 : 0xB0, A_DLG);
}

static int native_systems(int hot);

static void native_menu(void)
{
    const char *gname = boot_glos_name[0] ? boot_glos_name : "GLOS";
    int hot = boot_hotkey(), opt;

    if (!hot && starts_peek() >= 1 && con_here()) {  /* (the last start never came up: ten seconds for COM1's
                                                   terminal to ask for the options; none on a start that went well) */
        unsigned long __far *ticks = (unsigned long __far *)MK_FP(0x40, 0x6C), t0 = *ticks;
        log_line("GLOS's last start didn't come up: press a key on COM%u (or F8 here) within 10 seconds for its options",
                 con_base == 0x3F8 ? 1 : 2);
        while (!hot && *ticks - t0 < 182) {
            if (con_key())
                hot = con_hot = 1;
            else if (*(unsigned __far *)MK_FP(0x40, 0x1A) != *(unsigned __far *)MK_FP(0x40, 0x1C)) {
                union REGS r;
                r.h.ah = 0x00;
                int86(0x16, &r, &r);
                hot = r.x.ax == 0x4200;         /* (F8 at the keyboard; another key passes) */
            }
        }
    }
    if (hot)
        log_line("GLOS-BOOT menu hotkey%s", con_hot ? " console=1" : "");
    if (native_systems(hot) || !hot)
        return;
    video_mode3(0);                             /* GLOS alone, F8 or Shift: how it starts */
    opt = native_options(gname);
    boot_opt = opt < 0 ? OPT_NORMAL : opt;
    video_mode3(1);
}

/* The menu of the systems on the disk: 1 if it was shown (GLOS chosen: other systems never come back here), 0 if
   there is nothing else to start. hot: F8 or Shift at the start, which shows it when the timeout is 0. */
static int native_systems(int hot)
{
    static unsigned char mbr[512], bs[5][512];
    static char names[5][28];
    unsigned entry[5], n = 0, i, k, here = 99;
    unsigned long mb[5], __far *ticks = (unsigned long __far *)MK_FP(0x40, 0x6C), t0;
    union REGS r;
    int choice = 0, def = 0;
    const char *gname = boot_glos_name[0] ? boot_glos_name : "GLOS";
    char path[160];
    FILE *f;

    if (native_disk < 0x80 || native_sector(0, mbr) != 0 || mbr[510] != 0x55 || mbr[511] != 0xAA)
        return 0;
    /* The system that started from GLOS's own volume before GLOS did (DISK n INSTALL p's upgrade kept its boot
       sector as BOOTSECT.DOS in GLOS's folder): first, so that [boot] default = dos is it. */
    sprintf(path, "%sBOOTSECT.DOS", boot_dir);
    for (i = 0; boot_dir[0] && i < 4; i++) {
        unsigned char *e = mbr + 446 + i * 16;

        if (!e[4] || *(unsigned long *)(e + 8) != native_vol_lba())
            continue;
        if ((f = fopen(path, "rb")) != NULL) {
            if (fread(bs[0], 1, 512, f) == 512 && bs[0][510] == 0x55 && bs[0][511] == 0xAA
                && !loads(bs[0], "GLOSLDR SYS")) {
                entry[0] = i;
                mb[0] = *(unsigned long *)(e + 12) / 2048;
                strcpy(names[0], system_name(bs[0]));
                here = 0;
                n = 1;
                say("GLOS-BOOT dos-here partition=%u %s", i + 1, names[0]);
            }
            fclose(f);
        }
        break;
    }
    for (i = 0; i < 4; i++) {
        unsigned char *e = mbr + 446 + i * 16;
        unsigned long start = *(unsigned long *)(e + 8);

        if (!e[4] || e[4] == 0x05 || e[4] == 0x0F || e[4] == 0x85 || start == native_vol_lba())
            continue;                           /* (none, a box of logical drives, GLOS's own) */
        if (native_sector(start, bs[n]) != 0 || bs[n][510] != 0x55 || bs[n][511] != 0xAA)
            continue;                           /* (nothing to start there) */
        entry[n] = i;
        mb[n] = *(unsigned long *)(e + 12) / 2048;
        strcpy(names[n], system_name(bs[n]));
        n++;
    }
    if (!n)
        return 0;
    if (hot && boot_timeout == 0)
        boot_timeout = -1;                      /* (F8 or Shift: the menu, waiting, though it would start at once) */
    /* [boot] default: dos is the first other system listed, partition N the one on that partition; one that
       isn't there leaves GLOS the default, said so. dos_name names the dos default's entry (the first other). */
    if (boot_kind == 'd')
        def = 1;
    for (k = 0; boot_kind == 'p' && k < n; k++)
        if (entry[k] + 1 == (unsigned)boot_part)
            def = (int)k + 1;
    if (boot_kind == 'p' && !def)
        say("GLOS-BOOT menu default=partition %d none-there: GLOS", boot_part);
    if (boot_dos_name[0])
        strcpy(names[def > 0 ? def - 1 : 0], boot_dos_name);
    log_line("");
    log_line("This disk can start:");
    log_line("  1  %s", gname);
    for (k = 0; k < n; k++)
        if (k == here)
            log_line("  %u  %s (on GLOS's volume)", k + 2, names[k]);
        else
            log_line("  %u  %s (partition %u, %lu MB)", k + 2, names[k], entry[k] + 1, mb[k]);
    log_line("GLOS-BOOT menu choices=%u default=%d timeout=%d", n + 1, def + 1, boot_timeout);
    if (boot_timeout < 0)
        log_line("Press 1 to %u (Enter: %s)", n + 1, def ? names[def - 1] : gname);
    else
        log_line("%s starts in %d... (press 1 to %u, or Enter for it)", def ? names[def - 1] : gname, boot_timeout,
                 n + 1);
    choice = def;
    if (boot_timeout != 0) {                    /* (0: the default at once, nothing drawn) */
        unsigned x0 = (80 - MENU_W) / 2, h = n + 1 + 6, y0 = (25 - h) / 2, i, sel_was = 99;
        unsigned long total = boot_timeout > 0 ? (unsigned long)boot_timeout * 182 / 10 : 0, shown = ~0ul;
        int counting = boot_timeout >= 0, drawn = 0;
        unsigned rtc_was, rtc_secs = 0;
        char row[80];

        video_mode3(0);
        /* The BIOS's keyboard buffer emptied as the menu comes up (F8 was looked for already: boot_hotkey): a key
           there from before, a byte a keyboard controller's reset left (the P3, 2026-12-01, after native GLOS's
           own restart, never came back: the count, which any key stops, perhaps stopped by one), stops nothing. */
        *(unsigned __far *)MK_FP(0x40, 0x1A) = *(unsigned __far *)MK_FP(0x40, 0x1C);
        rtc_was = rtc_seconds();
        t0 = *ticks;
        for (;;) {
            unsigned long passed = *ticks - t0, left;
            unsigned rtc = rtc_seconds();
            unsigned char ah;
            unsigned key;

            /* (the CMOS clock's seconds too: a start whose BIOS tick stood still, after a warm reset that left the
               timer or the interrupt controllers as the last system had them, would never end its count) */
            if (rtc != rtc_was)
                rtc_secs += (rtc + 60 - rtc_was) % 60, rtc_was = rtc;
            if ((unsigned long)rtc_secs * 182 / 10 > passed + 36)
                passed = (unsigned long)rtc_secs * 182 / 10;
            left = passed < total ? total - passed : 0;

            if (!drawn) {                       /* (again after F8's dialog) */
                sprintf(row, " \x18\x19 Choose   Enter Start   1-%u That one   F8 How GLOS starts", n + 1);
                menu_frame(gname, row);
                menu_dialog(x0, y0, MENU_W, h, "Start which system?");
                drawn = 1, sel_was = 99;
            }
            if (choice != (int)sel_was) {       /* the list, the chosen one a black bar */
                for (i = 0; i <= n; i++) {
                    if (!i)
                        sprintf(row, " %s", gname);
                    else if (i - 1 == here)
                        sprintf(row, " %-24.24s GLOS's volume", names[i - 1]);
                    else
                        sprintf(row, " %-24.24s partition %u, %lu MB", names[i - 1], entry[i - 1] + 1, mb[i - 1]);
                    text(x0 + 2, y0 + 2 + i, row, (int)i == choice ? A_SEL : A_DLG, MENU_W - 4);
                }
                sel_was = (unsigned)choice;
                shown = ~0ul;                   /* (the count's line names the chosen one) */
            }
            /* (timeout off: no count, the menu waits for a key; 0: the default at once) */
            if (counting && passed >= total)
                break;
            if (shown != (counting ? COUNT_SECS(left) << 8 | COUNT_FULL(left, total) : 0xFFFFul)) {
                shown = counting ? COUNT_SECS(left) << 8 | COUNT_FULL(left, total) : 0xFFFFul;
                menu_count(x0 + 2, y0 + h - 3, choice ? names[choice - 1] : gname, left, total, counting);
            }
            if (!(key = menu_key()))
                continue;
            r.x.ax = key, ah = r.h.ah;
            if (counting) {                     /* any key stops the count, as GRUB's and Windows' menus do */
                counting = 0;
                log_line("GLOS-BOOT menu count stopped");
            }
            if (r.h.al == '\r')
                break;
            if (r.h.al >= '1' && r.h.al < '2' + n) {
                choice = r.h.al - '1';
                break;
            }
            if (r.h.al == 0 && ah == 0x42) {    /* F8: how GLOS starts; one chosen starts GLOS so, Esc comes back */
                int opt = native_options(gname);

                if (opt >= 0) {
                    boot_opt = opt;
                    choice = 0;
                    break;
                }
                drawn = 0;
                continue;
            }
            if (r.h.al == 0 || r.h.al == 0xE0) {        /* (an extended key: the arrows, also the keypad's) */
                if (ah == 0x48 && choice > 0)
                    choice--;
                else if (ah == 0x50 && choice < (int)n)
                    choice++;
                else if (ah == 0x47 || ah == 0x49)
                    choice = 0;
                else if (ah == 0x4F || ah == 0x51)
                    choice = (int)n;
            }
        }
        video_mode3(1);                         /* (the screen as the BIOS leaves it, for what starts next) */
    }
    if (!choice) {
        say("GLOS-BOOT menu chosen=1 glos");
        return 1;
    }
    k = (unsigned)choice - 1;
    say("GLOS-BOOT menu chosen=%d partition=%u %s", choice + 1, entry[k] + 1, names[k]);
    if (mbr[446 + entry[k] * 16] != 0x80) {     /* its partition the active one */
        for (i = 0; i < 4; i++)
            mbr[446 + i * 16] = i == entry[k] ? 0x80 : 0;
        if (native_sector_out(0, mbr) != 0)
            say("GLOS-BOOT menu active-flag error (started all the same)");
        else
            say("GLOS-BOOT menu active=%u", entry[k] + 1);
    }
    native_chain(mbr + 446, entry[k], bs[k]);
    return 1;                                   /* (not reached: the other system has the PC) */
}

/* How the BIOS reaches the disk GLOS started from, where it says: INT 13h 48h's interface type (EDD 3.0: the
   device path, its key BEDDh at 1Eh, the type's name at 28h). The kernel leaves USB to the BIOS when its drive
   C: is the BIOS's disk and this doesn't say it is something else (kernel/vm/vdos.c). */
static unsigned long native_if(void)
{
    static unsigned char p[0x4A];
    union REGS r;
    struct SREGS sr;

    if (native_disk < 0x80) {
        /* A drive of the floppies' numbers: a real floppy drive (08h's type 1 to 6, two heads, a floppy's
           sectors a track), or a USB stick a BIOS starts as one (the PCChips M925G's boot menu): not said. */
        struct bi_disk *d = &bi.boot_disk;
        segread(&sr);
        memset(&r, 0, sizeof r);
        sr.es = 0;
        r.h.ah = 0x08, r.h.dl = native_disk;
        int86x(0x13, &r, &r, &sr);
        return !r.x.cflag && r.h.bl >= 1 && r.h.bl <= 6 && d->heads == 2 && d->spt <= 36 ? BI_IF_OTHER : BI_IF_UNKNOWN;
    }
    memset(&r, 0, sizeof r);
    r.h.ah = 0x41, r.x.bx = 0x55AA, r.h.dl = native_disk;
    int86(0x13, &r, &r);
    if (r.x.cflag || r.x.bx != 0xAA55 || !(r.x.cx & 1))
        return BI_IF_UNKNOWN;
    memset(p, 0, sizeof p);
    *(unsigned *)p = 0x42;
    segread(&sr);
    memset(&r, 0, sizeof r);
    r.h.ah = 0x48, r.h.dl = native_disk;
    sr.ds = FP_SEG((void __far *)p);
    r.x.si = FP_OFF((void __far *)p);
    int86x(0x13, &r, &r, &sr);
    if (r.x.cflag || *(unsigned *)p < 0x42 || *(unsigned *)(p + 0x1E) != 0xBEDD)
        return BI_IF_UNKNOWN;
    if (!memcmp(p + 0x28, "USB", 3))
        return BI_IF_USB;
    if (!memcmp(p + 0x28, "ATA", 3))
        return BI_IF_ATA;
    return BI_IF_OTHER;
}

/* The disk GLOS started from as the BIOS describes it, for the kernel (bootinfo's boot_disk): 08h's geometry;
   a hard disk's extensions and size as disks_probe() asks them. */
static void native_boot_disk(void)
{
    static unsigned char p48[30];
    struct bi_disk *d = &bi.boot_disk;
    union REGS r;
    struct SREGS sr;

    memset(d, 0, sizeof *d);
    d->dl = native_disk;
    d->bps = 512;
    segread(&sr);
    memset(&r, 0, sizeof r);
    sr.es = 0;
    r.h.ah = 0x08, r.h.dl = native_disk;
    int86x(0x13, &r, &r, &sr);
    if (!r.x.cflag && (r.h.cl & 63)) {
        d->cyls = (unsigned long)(r.h.ch | ((r.h.cl & 0xC0) << 2)) + 1;
        d->heads = (unsigned long)r.h.dh + 1;
        d->spt = r.h.cl & 63;
    }
    d->sectors_lo = d->cyls * d->heads * d->spt;
    if (native_disk >= 0x80) {
        memset(&r, 0, sizeof r);
        r.h.ah = 0x41, r.x.bx = 0x55AA, r.h.dl = native_disk;
        int86(0x13, &r, &r);
        if (!r.x.cflag && r.x.bx == 0xAA55 && (r.x.cx & 1)) {
            d->flags |= BI_DISK_EDD;
            memset(p48, 0, sizeof p48);
            *(unsigned *)p48 = 0x1A;
            segread(&sr);
            memset(&r, 0, sizeof r);
            r.h.ah = 0x48, r.h.dl = native_disk;
            sr.ds = FP_SEG((void __far *)p48);
            r.x.si = FP_OFF((void __far *)p48);
            int86x(0x13, &r, &r, &sr);
            if (!r.x.cflag && (*(unsigned long *)(p48 + 16) || *(unsigned long *)(p48 + 20))) {
                d->flags |= BI_DISK_PARAMS | ((*(unsigned *)(p48 + 2) & 4) ? BI_DISK_REMOVE : 0);
                d->sectors_lo = *(unsigned long *)(p48 + 16);
                d->sectors_hi = *(unsigned long *)(p48 + 20);
                d->bps = *(unsigned *)(p48 + 24);
            }
        }
    }
}

/* A soft restart (glos restart) reads the volume's first sector again and jumps to it (stub.asm native_end): only
   where that sector is GLOS's own boot code, the one that loads GLOSLDR.SYS. Where another boot manager starts GLOS
   it is not (2026-12-13: p4cuda's soft restart came back to GRUB's menu; bench E's stopped at "NTLDR is missing.
   Press a key", its volume's first sector, at 63, GRUB's boot.img, EB 63 90). Then BI_F_NOSOFT, for the kernel to
   refuse glos restart, and the stub's copy of the sector's number FFFFFFFFh, so that the stub never jumps there.
   Looked at once, as the loader starts (again after each soft restart). */
static void soft_check(void)
{
    static unsigned char bs[512];
    int read = native_sector(bi.boot_lba, bs) == 0;

    if (read && bs[510] == 0x55 && bs[511] == 0xAA && loads(bs, "GLOSLDR SYS")) {
        say("GLOS-BOOT soft-restart=yes");
        return;
    }
    bi.flags |= BI_F_NOSOFT;
    *(unsigned long *)stub_data.boot_lba = 0xFFFFFFFFUL;
    if (!read)
        memset(bs, 0, 3);
    say("GLOS-BOOT soft-restart=no why=%s first=%02x%02x%02x", read ? "boot-sector" : "read", bs[0], bs[1], bs[2]);
}

/* GLOSLDR.SYS's (nstart.asm calls it): GLOS's files in \GLOS on the volume it started from (or the command line's
   folder). self is GLOSLDR.SYS's path there, C:\GLOS\GLOSLDR.SYS: the folder logic (kernel_path, read_key_file,
   read_boot, read_cfg) takes GLOS's folder from it, everything before its last backslash. */
void __cdecl native_main(void)
{
    static char self[84] = "C:\\GLOS\\GLOSLDR.SYS", tail[128], env[224];
    unsigned char __far *t = (unsigned char __far *)MK_FP(native_psp, 0x80);
    unsigned n = t[0] < 127 ? t[0] : 126, i;
    char *w, letter;
    unsigned char bios_imr[2];
    int code;

    bios_imr[0] = (unsigned char)inp(0x21);     /* (the PICs' masks as the BIOS left them: a soft restart puts them
    bios_imr[1] = (unsigned char)inp(0xA1);        back for its INT 13h, stub.asm's native_end) */
    _psp = native_psp;
    outp(0x3FB, 0x80); outp(0x3F8, 1); outp(0x3F9, 0); outp(0x3FB, 0x03);
    outp(0x3FA, 0xC7); outp(0x3FC, 0x03);
    for (i = 0; i < n; i++)
        tail[i] = (char)t[1 + i];
    tail[n] = 0;
    say("GLOS-BOOT step=start build=" GLOS_BUILD " native=1 disk=%02x psp=%04x tail=%s", native_disk, native_psp, tail);
    if (*(unsigned long __far *)MK_FP(0x40, 0xF0) == 0x52534C47UL) {   /* "GLSR": the stub's soft restart */
        *(unsigned long __far *)MK_FP(0x40, 0xF0) = 0;
        say("GLOS-BOOT restart=soft");
    }
    if (native_mount() != 0) {
        refuse("no-volume");
        return;
    }
    /* Its command line (the prelude's CMDLINE): the folder GLOS's files are in (a word that begins with a
       backslash: \GLOS if none) and GLOS's flags. Read before the menu, which takes GLOS.CFG's [boot] from that
       folder. (A folder of 67 characters at most, as when self named GLOS.EXE: "C:", it, "\GLOSLDR.SYS", a NUL) */
    for (w = strtok(tail, " \t"); w; w = strtok(NULL, " \t"))
        if (w[0] == '\\' && strlen(w) < sizeof self - 16)
            sprintf(self, "C:%s\\GLOSLDR.SYS", strupr(w));
    read_boot(self);
    read_next();                                /* (glos boot next's once: before the menu, which it decides) */
    native_menu();                              /* (another system chosen there never comes back) */
    read_starts();                              /* (the start count: GLOSK.PRV after two starts that never came up;
                                                   after the menu, so that a DOS start chosen there isn't one) */
    bi.cache_mode = BI_CACHE_ON;
    bi.boot_dl = native_disk;
    bi.boot_lba = native_vol_lba();
    stub_data.boot_dl = (unsigned char)native_disk;     /* (a soft restart's: the stub reads GLOS's boot sector) */
    stub_data.bios_imr[0] = bios_imr[0];                /* (... with the BIOS's masks, read as the loader began) */
    stub_data.bios_imr[1] = bios_imr[1];
    *(unsigned long *)stub_data.boot_lba = bi.boot_lba;
    soft_check();
    native_boot_disk();
    bi.boot_if = native_if();
    say("GLOS-BOOT step=disk dl=%02x if=%lu chs=%lu/%lu/%lu sectors=%lu flags=%lx volume=%lu", native_disk, bi.boot_if,
        bi.boot_disk.cyls, bi.boot_disk.heads, bi.boot_disk.spt, bi.boot_disk.sectors_lo, bi.boot_disk.flags,
        bi.boot_lba);
    /* The drives' letters, and this volume's in GLOS's own paths: it is C: only where MS-DOS would call it so. */
    letter = native_letters();
    self[0] = letter;
    bi.boot_drive = (unsigned long)(letter - 'A' + 1);
    say("GLOS-BOOT step=letters own=%c: volumes=%lu", letter, bi.n_vols);
    read_cfg(self);
    for (i = 0; i < n; i++)                     /* (strtok cut the tail up: the flags, a word at a time) */
        if (tail[i] == '/' && (i == 0 || !tail[i - 1]))
            flag_arg(tail + i);
    if (!(bi.flags & BI_F_ROUNDTRIP)) {
        /* The shell and the agent at once, with GLOS's own COMMAND.COM beside its files (S4d): GLOS runs
           AUTOEXEC.BAT (the root's, or [shell] autoexec's) and then its prompt; COMSPEC is GLOS's own
           COMMAND.COM; the master environment is PATH and COMSPEC (there is no DOS's to copy). With nothing
           under GLOS its end is the PC's: the stub stops or restarts it (stub.asm, sd_shell 2). */
        kernel_path(env, self);
        strcpy(strrchr(env, '\\') + 1, "COMMAND.COM");
        if (!bi.comspec[0])                     /* ([shell] comspec = in GLOS.CFG first) */
            strcpy(bi.comspec, env);
        if (access(bi.comspec, 0) == 0)
            bi.flags |= BI_F_OWNCMD;
        if (!bi.autoexec[0]) {
            strcpy(bi.autoexec, "C:\\AUTOEXEC.BAT");
            bi.autoexec[0] = letter;
        }
        if (access(bi.autoexec, 0) != 0)
            bi.autoexec[0] = 0;
        shell = 1;
        stub_data.shell = 2;
        kernel_path(env, self);
        *strrchr(env, '\\') = 0;
        memmove(env + 5, env, strlen(env) + 1);
        memcpy(env, "PATH=", 5);
        strcat(env, ";C:\\");
        env[strlen(env) - 3] = letter;
        n = strlen(env) + 1;
        n += (unsigned)sprintf(env + n, "COMSPEC=%s", bi.comspec) + 1;
        /* OS_NAME=GLOS (FreeDOS's variable): an AUTOEXEC.BAT that a DOS start and this one share can tell them apart,
           IF "%OS_NAME%"=="GLOS" GOTO ... (the 486's, 2026-12-03: its DOS's lines put GLOS.BAK back over GLOS.CFG at
           every native start). Machines have it from the shell's environment. */
        n += (unsigned)sprintf(env + n, "OS_NAME=GLOS") + 1;
        env[n++] = 0;                           /* (the strings' end, and no program's name after them) */
        env[n++] = 0;
        env[n++] = 0;
        if (envsize < 256) envsize = 256;
        if (envsize > 32768U) envsize = 32768U;
        stub_data.env_src = far_addr(env);
        stub_data.env_len = n;
        stub_data.env_paras = ((envsize > n ? envsize : n) + 15) >> 4;
        say("GLOS-BOOT step=shell comspec=%s autoexec=%s", bi.comspec, bi.autoexec);
    }
    code = glos_main(self);
    /* Another kernel than the usual (BOOTNEXT's once, an update's trial: UP2; or GLOSK.PRV, the start count's)
       refused for its file (missing, damaged, cut short): the usual kernel instead, said, rather than a PC stopped
       at the refusal with no one there (an update's restart, at night). Its start count is as BOOTNEXT's left it;
       an update's trial not kept is the usual kernel's to undo (kernel/core/update.c). */
    if (code == 2 && strcmp(kname, "GLOSK.BIN") && refused_why
        && (!strcmp(refused_why, "no-kernel") || !strcmp(refused_why, "bad-kernel")
            || !strcmp(refused_why, "short-kernel"))) {
        say("GLOS-BOOT kernel=%s refused (%s): GLOSK.BIN instead", kname, refused_why);
        strcpy(kname, "GLOSK.BIN");
        bi.flags &= ~BI_F_OTHERKERNEL;
        refused_why = 0;
        code = glos_main(self);
    }
    say("GLOS-EXIT code=%d", code);            /* (a start that failed: once resident, the stub ends) */
}
