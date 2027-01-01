/* GLOS boot contract, version 1 (docs/supervisor.md §2): what the loader (GLOSLDR.SYS,
 * 16-bit, Open Watcom) hands the kernel (32-bit, gcc). Every field is 32 bits or an
 * array of them, so both compilers lay it out the same way. Fields GLOS.EXE alone
 * filled (the loader's DOS build, gone at hosted mode's end, step 7c) are kept where
 * they were, with the same version, and marked unused: the kernel refuses a version or
 * size it doesn't know, and a new loader must still start the kept previous kernel. */
#ifndef GLOS_BOOTINFO_H
#define GLOS_BOOTINFO_H

#ifdef __WATCOMC__
typedef unsigned long  bi_u32;
#else
typedef unsigned int   bi_u32;
#endif

#define BOOTINFO_MAGIC   0x4F4F4247UL           /* "GBOO" */
#define BOOTINFO_VERSION 18

#define KERNEL_MAGIC     0x4B4F4C47UL           /* "GLOK", first word of GLOSK.BIN */
#define KERNEL_SUM       0x4D555341UL           /* "ASUM", its fifth: the sixth is the Adler-32 of bytes 24.. */
#define KERNEL_LINK      0xC0100000UL           /* where the kernel is linked */
#define KERNEL_PDE       0x300                  /* page-directory slot of 0xC0000000 */
#define KERNEL_TABLES    2                      /* (2026-12-25, the owner's choice: the image was at 749 of one table's
                                                   768 pages) the image's page tables, KERNEL_PDE on: 1,792 pages from
                                                   C0100000h. A loader from before maps one: it can't start a kernel
                                                   of more than 768 pages (its bss cleared through that mapping) */
#define KERNEL_MAX_PAGES (KERNEL_TABLES * 1024u - 0x100u)

/* Selectors in the loader's GDT, kept by the kernel's (supervisor.md §3.1). */
#define BOOT_SEL_CODE32  0x08
#define BOOT_SEL_DATA32  0x10
#define BOOT_SEL_CODE16  0x38                   /* base = loader CS * 16 */
#define BOOT_SEL_DATA16  0x60                   /* base = loader DS * 16 (40h is clients' BIOS data) */

#define BI_MEM_RANGES    32
#define BI_MEM_FREE      1                      /* usable by GLOS */
#define BI_MEM_RESERVED  2

#define BI_MODE_RAW      0                      /* no XMS driver: GLOS owns extended memory (the loader's, always) */
#define BI_MODE_XMS      1                      /* GLOS owns the XMS blocks it locked (GLOS.EXE's; none since 7c) */

/* Command-line flags. */
#define BI_F_ROUNDTRIP   0x0001                 /* /ROUNDTRIP: tick for a second, report, return */
#define BI_F_GDB         0x0002                 /* /GDB: stop in the gdb stub on COM2 first */
#define BI_F_VM          0x0004                 /* the system VM: DOS runs on in V86 mode (M2); all but /ROUNDTRIP */
#define BI_F_SELFTEST    0x0008                 /* /SELFTEST: scheduler test threads beside the VM (M3) */
#define BI_F_NOVME       0x0010                 /* /NOVME: trap every INT and CLI/STI even with VME (M3) */
#define BI_F_SHELL       0x0020                 /* GLOS is the DOS shell (SHELL=, supervisor.md §2.2) */
#define BI_F_AGENT       0x0040                 /* the agent: SSH commands run in DOS (set with BI_F_VM) */
#define BI_F_DPMITRACE   0x0080                 /* /DPMITRACE: every INT 31h call and its result on COM1 */
#define BI_F_DIRECT      0x0100                 /* /DIRECT: every session in direct mode (M4e: the gate's runs) */
#define BI_F_OWNCMD      0x0800                 /* GLOS's own COMMAND.COM is beside GLOS's files (S4c) */
#define BI_F_NOCARD      0x0400                 /* [net] card = off: no network card is looked for */
#define BI_F_VERBOSE     0x0200                 /* /VERBOSE: the kernel's log lines on the text screen too */
#define BI_F_NATIVE      0x1000                 /* GLOSLDR.SYS started GLOS, no DOS under it: every start since
                                                   hosted mode's end (GLOS's own DOS in the system VM) */
#define BI_F_BIOSDISK    0x2000                 /* /BIOSDISK: a native boot's C: by the BIOS's calls, an IDE disk too */
#define BI_F_SHAREIRQ    0x4000                 /* /SHAREIRQ (a test's): the first PCI sound card's line made the
                                                   first network card's (pci.c: Loop A's boards share none) */
#define BI_F_RTLCPLUS    0x8000                 /* /RTLCPLUS (a test's): an RTL8139C+ driven in its C+ mode by
                                                   drv/rtl8169.c (86Box models that mode, and has no 8169) */
#define BI_F_OTHERKERNEL 0x10000                /* (native) this start's kernel isn't GLOSK.BIN: BOOTNEXT's once, or the
                                                   start count's fallback to GLOSK.PRV; the kernel leaves the count be */
#define BI_F_SAFE        0x20000                /* the start-up menu's F8, safe start: GLOS's own drivers set aside
                                                   for this start (cfg_aside; docs/v1/native-dos.md, the boot manager) */
#define BI_F_NODESK      0x40000                /* ... text console only: no desktop this start */
#define BI_F_USBCARD     0x80000                /* [net] card = usb: no PCI or ISA card claimed; a USB network adapter
                                                   is the card when it comes (U10, kernel/drv/usbnet.c) */
#define BI_F_NOSOFT      0x100000               /* (native) no soft restart: the volume's first sector isn't GLOS's boot
                                                   code (it doesn't load GLOSLDR.SYS: another boot manager's, GRUB's on
                                                   the benches, 2026-12-13), so glos restart is refused and the stub's
                                                   copy of boot_lba is FFFFFFFFh (loader/main.c, stub.asm native_end) */
#define BI_F_KMODLATE    0x200000               /* /KMODLATE (a test's, K5b): the drivers' graphics turn 8 s late, so a
                                                   boot desktop comes up before its module, which gives it its engine
                                                   after (display.c late_engine) */
/* (2027-01-01, the dashboard's D1: docs/v1/apps/dashboard-plan.md §9 item 2) This start's shell, F8's or BOOTNEXT's,
   over GLOS.CFG's [boot] shell (kcfg_shell_mode): the desktop, the dashboard; console, GLOS.CFG's [boot] shell =
   console made a text start by the loader ([display] mode left as the file has it). An older loader sets none. */
#define BI_F_SHELL_DESK  0x400000
#define BI_F_SHELL_DASH  0x800000
#define BI_F_SHELL_CON   0x1000000

/* glos_call() functions (the ARPL at bp_call_off, AX = fn, EBX = arg). */
#define GLOS_CALL_LEAVE  1                      /* stop the VM, back to real mode; arg = exit code */
#define GLOS_CALL_DOSPTR 2                      /* unused since M3: bootinfo.indos and .sda instead */
#define GLOS_CALL_EXEC   3                      /* unused since M3: RESIDENT gives the PSP */
#define GLOS_CALL_NEXT   4                      /* the stub asks what to do; arg = how the last EXEC ended
                                                   (INT 21h 4Dh's AX, 10000h + the error if EXEC failed,
                                                   FFFFFFFFh: nothing ran); EAX = 1: EXEC the stub's
                                                   path/tail; 2: halt until an interrupt, then ask again;
                                                   3: INT 21h with stub_data.dregs, then ask again with
                                                   FFFFFFFEh; 4: GLOS leaves, copy the stub down and say
                                                   where (DOWN). FFFFFFFDh (M6): the program runs on as a
                                                   GLOS app, and the kernel sent the stub to detached_off */
#define GLOS_CALL_RESIDENT 5                    /* the stub moves to arg:0, right after the loader's PSP; EAX = 0,
                                                   or the segment of the upper-memory page the kernel copied it
                                                   to (docs/upper-memory.md), where it goes on */
#define GLOS_CALL_DOWN   6                      /* after NEXT's EAX = 4 (GLOS leaves, the stub is in a page):
                                                   the stub copied itself to arg:0 in conventional memory, or
                                                   found no room (arg = 0: GLOS stays) */

struct bi_range { bi_u32 base, length, type; };

/* M4e: a [program NAME.EXT] section of GLOS.CFG (supervisor.md §11.2). */
#define BI_PROFILES      16
#define BI_PROF_ENV      192
#define BI_PROF_DIRECT   0x0001                 /* direct = 1: the session runs at IOPL 3 (E3) */
#define BI_PROF_LEARNED  0x0002                 /* direct = learned: GLOS's watchdog chose it (session_learn_direct) */
#define BI_PROF_LIBRARY  0x0004                 /* direct = library: the Games library's, a game known to need it;
                                                   these two are GLOS's own: direct mode but where soft FM plays */
#define BI_MEM_NONE      0xFFFFFFFFu            /* memory = none: no limit (bi_profile.memory_kb) */
struct bi_profile {
    char name[16];                              /* NAME.EXT, upper case; empty: an unused slot */
    bi_u32 flags;                               /* BI_PROF_* */
    bi_u32 memory_kb;                           /* memory = KB: the most DPMI, XMS and EMS memory it is given;
                                                   0 auto ([dos] memory for a plain DOS program, none for an
                                                   app or a DOS-GL program), BI_MEM_NONE none */
    char env[BI_PROF_ENV];                      /* env = NAME=VALUE lines: each string NUL-ended, then a NUL */
};

/* Version 5: a hard disk as the BIOS describes it (INT 13h 08h, 41h, 48h), for the disk cache. */
#define BI_DISKS         4
#define BI_VOLS          16
#define BI_DISK_EDD      0x0001                 /* 41h: the extended calls (42h-44h, 47h, 48h) */
#define BI_DISK_REMOVE   0x0002                 /* 48h: removable media */
#define BI_DISK_PARAMS   0x0004                 /* 48h answered: sectors and bps are its */
struct bi_disk {
    bi_u32 dl, flags;                           /* 80h, 81h, ...; BI_DISK_* */
    bi_u32 cyls, heads, spt;                    /* 08h's geometry (cylinders counted, not the last one's number) */
    bi_u32 sectors_lo, sectors_hi;              /* 48h's count; else cyls x heads x spt */
    bi_u32 bps;                                 /* 48h's bytes a sector; else 512 */
};
#define BI_CACHE_OFF     0
#define BI_CACHE_ON      1
#define BI_CACHE_VERIFY  2                      /* every hit read from the disk as well and compared */
#define BI_CACHE_COUNT   3                      /* nothing kept: INT 13h counted (the plan's C0) */
#define BI_CACHE_PARAS   257                    /* 4,096 bytes for a block, 16 for its DAP */

struct bootinfo {
    bi_u32 magic, version, size;
    bi_u32 flags;
    bi_u32 mode;                                /* BI_MODE_* */
    bi_u32 n_ranges;
    struct bi_range range[BI_MEM_RANGES];       /* physical memory GLOS may use, above 1 MB */
    bi_u32 kernel_phys, kernel_size;            /* the image in extended memory (contiguous) */
    bi_u32 kernel_total;                        /* image plus zeroed bss, rounded to pages */
    bi_u32 pd_phys;                             /* the loader's page directory */
    bi_u32 cs_base, ds_base;                    /* the loader's real-mode CS and DS, times 16 */
    bi_u32 ret_off;                             /* offset of pm_ret in the loader's code segment */
    bi_u32 cpu_family;                          /* 4, 5, 6 */
    bi_u32 cpuid_edx;                           /* CPUID 1 EDX, 0 without CPUID */
    bi_u32 pic_mask;                            /* master in bits 0-7, slave in 8-15, as found */
    bi_u32 video_mode;                          /* INT 10h 0Fh */
    bi_u32 a20_initial;                         /* 1 if A20 was on when GLOS started */
    bi_u32 result;                              /* the kernel's exit code */
    /* version 1, M2: resuming the loader in V86 mode */
    bi_u32 vm_resume_off;                       /* _vm_resume in the loader's code segment */
    bi_u32 vm_state_off;                        /* save_ss, save_sp, save_ds (words) there */
    bi_u32 bp_call_off;                         /* the ARPL of glos_call() */
    bi_u32 bp_xms_off;                          /* the ARPL of the XMS entry point (entry + 5) */
    bi_u32 sda;                                 /* DOS's swappable data area (linear), 0 unknown (the loader's 0: the
                                                   kernel's own DOS sets it, vdos.c) */
    bi_u32 kill_off, kill_sp;                   /* _glos_kill and its stack's top, in the code segment */
    bi_u32 xms_ver, xms_rev, xms_hma;           /* unused since hosted mode's end (step 7c): XMS mode's 00h */
    bi_u32 hma_used;                            /* unused since hosted mode's end (step 7c): XMS mode's HMA taken */
    bi_u32 xms_table;                           /* unused since hosted mode's end (step 7c): XMS mode's handles */
    /* M3 */
    bi_u32 indos;                               /* DOS's InDOS flag (linear) (as sda: the kernel's own DOS's) */
    bi_u32 lol;                                 /* DOS's List of Lists (INT 21h 52h, linear), 0 unknown (as sda) */
    bi_u32 font16, font14, font8, font8hi;      /* the video BIOS's 8x16, 8x14 and 8x8 (two halves) fonts */
    /* M4a: the DPMI host's real-mode side, in the stub's segment */
    bi_u32 bp_dpmi_off, bp_nest_off, bp_raw_off;        /* mode switch, nested-call return, raw switch */
    bi_u32 retf_off, int21_off, rmcb_off;               /* a RETF, INT 21h, 32 callback ARPLs */
    bi_u32 bp_term_off;                         /* M4b: a client's terminate address (PSP:0Ah) */
    bi_u32 int2f_entry;                         /* M4c: GLOS's INT 2Fh entry, in the IVT's chain: a far pointer,
                                                   PSP:BI_INT2F_PSP in GLOS's PSP, which stays put below 640K */
    bi_u32 stub_paras;                          /* the resident stub's size, in paragraphs */
    bi_u32 sb_port;                             /* M4e: BLASTER's A (a session's end resets the DSP), 0 none */
    /* M3: GLOS as the shell (BI_F_SHELL) */
    char comspec[80];                           /* COMMAND.COM, for batch files and the console (and the agent's) */
    char autoexec[80];                          /* run first through COMSPEC /C; empty: none */
    char console[128];                          /* unused since hosted mode's end (step 7c): [shell] console */
    /* M3: KEYS\ in GLOS's folder, read at start (the kernel has no files yet) */
    unsigned char seed[32];                     /* KEYS\SEED.BIN: entropy from the last run */
    bi_u32 seed_len;
    char hostkey[1024];                         /* KEYS\HOSTKEY: OpenSSH private key (ed25519, unencrypted) */
    bi_u32 hostkey_len;
    char authkeys[2048];                        /* KEYS\AUTHKEYS: authorized_keys lines (ssh-ed25519) */
    bi_u32 authkeys_len;
    struct bi_profile profiles[BI_PROFILES];    /* M4e: GLOS.CFG's [program] sections */
    char hostname[16];                          /* M5: GLOS.CFG's [net] hostname (letters, digits, hyphens); empty: "glos" */
    bi_u32 detached_off;                        /* M6: where the stub goes on when the program it EXECed became an app */
    bi_u32 display_w, display_h, display_bpp;   /* M6: GLOS.CFG's [display] mode = WxHxBPP; 0: no desktop (text mode) */
    bi_u32 display_flags;                       /* M7: BI_DISPLAY_ */
    bi_u32 gpu_watchdog_ms;                     /* M8: [display] gpu_watchdog = MS (0: 500 ms; FFFFFFFFh: off) */
    bi_u32 sb_irq, sb_dma8, sb_dma16;           /* M8: BLASTER's (or [sound] blaster's) I, D and H; FFh: not given */
    bi_u32 sound_rate;                          /* M8: [sound] rate = HZ (0: 22050) */
    bi_u32 sound_flags;                         /* M8: BI_SOUND_ */
    char cfg_path[80];                          /* M9: GLOS.CFG (in GLOS's folder), which the kernel keeps and writes */
    /* version 5: the disk cache (docs/disk-cache.md) */
    bi_u32 cache_mode;                          /* BI_CACHE_*: [cache] enabled, or /CACHE= */
    bi_u32 cache_size_mb;                       /* [cache] size: 0 auto */
    bi_u32 cache_paras;                         /* paragraphs kept after the resident stub: the block buffer */
    bi_u32 smartdrv;                            /* unused since hosted mode's end (step 7c): SMARTDRV was there */
    bi_u32 n_disks;
    struct bi_disk disks[BI_DISKS];             /* the BIOS's hard disks, 80h on, as INT 13h describes them */
    /* version 6: upper memory (docs/upper-memory.md) */
    bi_u32 stub_page;                           /* [memory] stub_page or /STUBPAGE=: BI_PAGE_OFF, BI_PAGE_AUTO, or
                                                   the segment named (C800h-EF00h) */
    /* version 7: MIDI (docs/v1/phase-b.md step 10) */
    bi_u32 sb_mpu;                              /* BLASTER's (or [sound] blaster's) P: the MPU-401's port; 0: not given */
    /* version 8: the cable link (docs/cable.md) */
    bi_u32 cable_role;                          /* [net] cable = server | client COMn [BAUD]: BI_CABLE_*; 0: off */
    bi_u32 cable_com;                           /* 1 to 4: COM1 to COM4; 17 to 19: LPT1 to LPT3 (a parallel cable) */
    bi_u32 cable_baud;                          /* 0: 115200 */
    /* version 9 */
    bi_u32 boot_drive;                          /* the drive GLOS started from: 1 A:, 3 C:; 0: not said (the letter of
                                                   the loader's volume; GLOS.EXE's was DOS's INT 21h 3305h) */
    /* version 10 (phase F: the Devices page) */
    char dev_off[192];                          /* [devices] off as GLOS starts: the devices GLOS's drivers leave to
                                                   DOS (the network card's driver looks before the kernel has read
                                                   GLOS.CFG); empty: none */
    /* version 11: GLOS's own IDE driver (docs/v1/native-dos.md, N1c) */
    bi_u32 cache_driver;                        /* [cache] driver: 0 bios, 1 glos, 2 glos-read (its reads only) */
    /* version 12: a native boot's disk (docs/v1/native-dos.md, the BIOS's disks) */
    bi_u32 boot_dl;                             /* the BIOS's number of the disk GLOSLDR.SYS came from */
    bi_u32 boot_if;                             /* how the BIOS reaches it, where it says (INT 13h 48h, EDD 3.0's
                                                   interface type): BI_IF_* */
    /* version 13: ... and that disk as the BIOS describes it (spt 0 and no BI_DISK_PARAMS: not said). A BIOS may
       start a USB stick as a drive of the floppies' numbers (00h: the owner's PCChips M925G), which `disks` hasn't */
    struct bi_disk boot_disk;
    /* version 14: the first sector on that disk of the volume GLOS started from (its partition's start; 0: the disk
       is the volume), as the loader found it */
    bi_u32 boot_lba;
    /* version 15: a native start's drives (docs/v1/native-dos.md, stage 3): the FAT volumes of the BIOS's hard
       disks with the letters the loader gave them, MS-DOS's order (kernel/disk/letters.c), so that C:\GAMES is the
       same folder under GLOS as under the DOS or the Windows on the same PC. boot_drive (version 9) is the letter
       of the volume GLOS started from, and the loader's paths (comspec, autoexec, cfg_path) begin with it. */
    bi_u32 n_vols;
    struct bi_vol {
        bi_u32 dl;                              /* the BIOS's number of its disk */
        bi_u32 letter;                          /* 2: C:; FFFFFFFFh: none */
        bi_u32 type, flags;                     /* the partition's type byte; BI_VOL_* */
        bi_u32 start, sectors;                  /* on the disk */
    } vols[BI_VOLS];
    /* version 16: [memory] ems (N4's EMS: kernel/vm/emsvm.c, which starts before the kernel reads GLOS.CFG) */
    bi_u32 ems_kb;                              /* 0: auto; BI_EMS_OFF: off; else the KB (64 to 32768) */
    bi_u32 display_card;                        /* [display] card: 0 auto (the BIOS's); else BI_CARD_SET |
                                                   bus << 8 | device << 3 | function */
    /* version 18: settings set aside for this start (the start-up menu's F8: a safe start, the text console):
       "section.key=value" lines, '\n' between them, which the kernel's own readers get in place of GLOS.CFG's
       (kcfg_get; never written to the file, nor what apps read: kcfg_get_file); empty: none */
    char cfg_aside[256];
};
#define BI_CARD_SET 0x80000000u
#define BI_EMS_OFF 0xFFFFFFFFu
#define BI_VOL_OWN     1u                       /* the volume GLOS started from */
#define BI_VOL_DOS     2u                       /* a DOS's or a Windows's own (by its boot sector) */
#define BI_VOL_ACTIVE  4u
#define BI_VOL_LOGICAL 8u                       /* a logical drive of the extended partition */
#define BI_VOL_REMOVABLE 16u                    /* a floppy drive (A:, B:): its disk is looked at when it is used */
#define BI_IF_UNKNOWN 0u
#define BI_IF_ATA     1u                        /* "ATA", "ATAPI" */
#define BI_IF_USB     2u
#define BI_IF_OTHER   3u                        /* SCSI, 1394, a real floppy drive, ... */
#define BI_CABLE_SERVER 1u
#define BI_CABLE_CLIENT 2u
#define BI_INT2F_PSP 0x5Cu                     /* PSP:5Ch, the FCB area, which GLOS's own PSP doesn't use */
#define BI_PAGE_OFF  0u
#define BI_PAGE_AUTO 1u
#define BI_SOUND_OFF 1u                         /* [sound] mixer = off: GLOS leaves the Sound Blaster to programs */
#define BI_DISPLAY_NOACCEL 1u                   /* [display] accel = off: the CPU draws the desktop, on a Matrox card too */

/* The resident stub's data (loader/stub.asm), at offset 0 of its segment.
   Byte arrays and naturally aligned fields only: no compiler pads it. The kernel
   takes some fields by offsetof: those GLOS.EXE alone used stay where they were,
   marked unused (step 7c), and the loader leaves them 0. */
struct stub_data {
    unsigned char mode, a20init, resident, nxms;        /* mode, nxms: unused since hosted mode's end (step 7c) */
    unsigned char shell, realmode;                      /* shell 2: GLOS is the shell; realmode: unused (step 7c) */
    unsigned short extra_paras;                 /* kept after the stub when it goes resident (the cache's buffer) */
    bi_u32 xms;                                 /* unused since hosted mode's end (step 7c): the XMS driver's entry */
    unsigned short handles[4];                  /* unused since hosted mode's end (step 7c): XMS handles */
    bi_u32 env_src;                             /* far pointer: the master environment to install */
    unsigned short env_len, env_paras;          /* its bytes; the block to allocate (0: keep ours) */
    char path[80];                              /* EXEC: the program, ASCIIZ */
    unsigned char tail[128];                    /* EXEC: length, text, CR */
    char comspec[80];                           /* unused since hosted mode's end (step 7c) as the shell's fallback
                                                   COMSPEC; its end the kernel's own (v86.c STUB_INT10 at 72,
                                                   dpmi/rmcall.c at 76) */
    unsigned char fbtail[64];                   /* unused since hosted mode's end (step 7c): the fallback's tail */
    unsigned short dregs[9];                    /* NEXT 3: INT 21h with AX BX CX DX SI DI DS ES; then
                                                   what came back, and FLAGS (the DOS server) */
    unsigned short keep_psp;                    /* unused since hosted mode's end (step 7c: the stub; 7d: the
                                                   kernel's int2f_unhook): leaving to DOS with INT 2Fh hooked over,
                                                   the PSP kept (31h) with the pass-through at PSP:5Ch */
    unsigned short vbe_list[128];               /* display modes M7: the VBE mode list (4F00h's VideoModePtr) a
                                                   DPMI program is shown, the BIOS's numbers and GLOS's own, 0FFFFh
                                                   at its end (kernel/gfx/display.c display_vbe) */
    unsigned char boot_dl;                      /* (native) the start's disk and its volume's first sector, for a
                                                   soft restart: the stub's alone (bytes: no padding either side);
                                                   FFFFFFFFh: none (BI_F_NOSOFT), the stub never jumps there */
    unsigned char boot_lba[4];
    unsigned char bios_imr[2];                  /* (native) the PICs' masks as the BIOS had them (master, slave), put
                                                   back by a soft restart before its INT 13h (p4cuda, 2026-12-10) */
};

#endif
