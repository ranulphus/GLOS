/* Loadable drivers (docs/v1/loadable-drivers-plan.md; the owner, 2026-12-16): the network cards', the sound cards'
 * and graphics' drivers kept out of the kernel's image, carried in GLOSK.BIN as a pack after it, and at the start
 * the ones this PC needs linked into the kernel's memory by name against the functions it exports to them.
 *
 * A driver is an ELF32 relocatable object (ld -r of its sources, built with the kernel's flags and -fno-common),
 * with one global object, glos_kmod (struct kmod): what kind it is, its name, the driver ABI it was built for, and
 * its entries. kmodlink.c links one (pure: host tested, tests/host/kmod_test.c); kpack's functions read the pack. */
#ifndef K_KMOD_H
#define K_KMOD_H

#include "types.h"

#define KMOD_MAGIC 0x444F4D4Bu                  /* "KMOD" */
#define KMOD_ABI   1u                           /* raised when an exported function's meaning, or a structure a
                                                   driver shares with the kernel, changes */

enum { KMOD_NET = 1, KMOD_SOUND = 2, KMOD_GFX = 3 };

struct kmod {                                   /* each driver's glos_kmod */
    u32 magic, abi;                             /* KMOD_MAGIC, KMOD_ABI */
    u8 kind, order;                             /* KMOD_*; its turn among its kind's (today's probe order) */
    u16 flags;                                  /* 0 */
    char name[12];                              /* its name, NUL-ended: "ne2k", "hda", "mga" */
    int (*start)(void);                         /* NET: its probe (0: it claimed a card); SOUND: its init (0: its card
                                                   found); GFX: its probe */
    const void *ops;                            /* SOUND: its struct sound_card; GFX: its ops; NET: none */
};

/* ---- the kernel's exports (kernel/kexports.list, made into build/kernel/kexports.c by tools/mkexports.py) */

struct kmod_export {
    const char *name;
    u32 addr;
};
extern const struct kmod_export kmod_exports[];
extern const u32 kmod_nexports;

/* ---- kernel/core/kmod.c: the pack read once at the start, a kind's drivers linked and started */

struct bootinfo;
void kmod_init(const struct bootinfo *bi);      /* the pack from the kernel's own file (after the boot volume is up) */
int kmod_probe(u8 kind);                        /* a kind's drivers in order until one claims: 0, or -1 none */
int kmod_probe_range(u8 kind, u32 lo, u32 hi);  /* ... those whose order is lo to hi */
int kmod_wait_read(u32 ms);                     /* (K4) the pack read: 0, or -1 after ms */
void kmod_sound_done(void);                     /* (K4) the mixer's turn over: the pack let go once the network's is */
struct bootinfo;
const struct bootinfo *boot_info(void);
const void *kmod_ops(u8 kind);
int kmod_gfx_over(void);                        /* (K5) 1 once the graphics modules have had their turn */                  /* (K5) the first linked driver of a kind's ops, or 0 */         /* (K4) the start's bootinfo, a driver's (its layout the loader's) */
void kmod_done(void);                           /* the start's choices made: the pack let go (unless still wanted) */
void kmod_net_later(int selftest);              /* main.c: the loadable network cards' turn, in kmod's thread */
int kmod_net_pending(void);                     /* ... still to come: a card may yet be claimed */
void kmod_net_settled(void);                    /* the network's fallback over: the pack let go */
u32 kpack_after_image(const char *path, u32 limit);   /* a received kernel's pack after its image: the length */
u32 boot_flags(void);                         /* the start's BI_F_ flags (a driver's: vm's layout not its) */
u32 kmod_stat(char *buf, u32 max);              /* glos kmod */

/* ---- kmodlink.c: one driver object linked */

typedef u32 (*kmod_resolve)(void *ctx, const char *name);    /* an exported function's or object's address, 0: none */
typedef void *(*kmod_alloc)(void *ctx, u32 bytes);            /* zeroed memory (its own alignment: kmod_link aligns) */

struct kmod_image {
    void *raw;                                  /* what kmod_alloc gave (to free) */
    u8 *base;                                   /* the driver's first byte, aligned as its sections want */
    u32 size;                                   /* its bytes from base */
    const struct kmod *head;                    /* its glos_kmod */
};

/* obj's len bytes linked: its allocated sections laid out in memory from alloc, its symbols resolved (its own, or
   res's for the ones it uses but hasn't: the kernel's exports), its relocations applied (R_386_32, R_386_PC32, and
   R_386_PLT32 as PC32), its glos_kmod found and checked. 0, or -1 with *why (a word, for the log) and *what (the
   symbol, section or type it was about, or ""); memory alloc gave is then the caller's to free (out->raw). */
int kmod_link(const u8 *obj, u32 len, kmod_resolve res, kmod_alloc alloc, void *ctx, struct kmod_image *out,
              const char **why, const char **what);

/* ---- the pack (tools/mkpack.py): its header, then its entries, then the drivers' objects */

#define KPACK_MAGIC 0x4B41504Bu                 /* "KPAK" */

struct kpack_head {
    u32 magic, count;                           /* KPACK_MAGIC; its entries */
    u32 bytes;                                  /* the whole pack's, this header included */
    u32 adler;                                  /* Adler-32 of everything after this header */
};

struct kpack_entry {
    char name[12];                              /* the driver's (its glos_kmod's), NUL-ended */
    u8 kind, order;                             /* as its glos_kmod's */
    u16 pad;
    u32 off, len;                               /* its object: from the pack's first byte, its bytes */
    u32 adler;                                  /* its object's Adler-32 */
};

/* The pack's place in the kernel's own file (tools/mkpack.py append): the file's last 24 bytes. stamp: the image's
   own sum (its header's KERNEL_SUM word), so that a kernel takes only its own build's pack. */
#define KPACK_TRAILER 0x4B415047u               /* "GPAK" */

struct kpack_trailer {
    u32 magic, off, len;                        /* KPACK_TRAILER; the pack's first byte in the file, its bytes */
    u32 adler, flags;                           /* the pack's Adler-32 (as stored); 0, or KPACK_DEFLATED */
    u32 stamp;                                  /* the image's KERNEL_SUM word */
};

/* (2026-12-18, kpackz) A pack stored deflated (the trailer's KPACK_DEFLATED): its head, then the pack as raw deflate
   (tools/mkpack.py append). 67 KB of network drivers took 25 KB so, on the 1200 KB setup floppy that had 13 KB to
   spare. bytes is where kpack_head's is: a file's length to its pack's end is found either way (kpack_after_image). */
#define KPACK_DEFLATED 1u
#define KPACK_ZMAGIC 0x5A41504Bu                /* "KPAZ" */
struct kpack_zhead {
    u32 magic, raw;                             /* KPACK_ZMAGIC; the pack's bytes unpacked */
    u32 bytes;                                  /* as stored, this head included */
    u32 raw_adler;                              /* Adler-32 of the pack unpacked */
};

/* The trailer t (the last 24 bytes of a file of file_len bytes) checked: its pack ends where the trailer begins, and
   its stamp is `stamp`. 0, or -1 with *why ("no-pack": none; "other-build": another kernel's; "bad-trailer"). */
int kpack_trailer(const struct kpack_trailer *t, u32 file_len, u32 stamp, const char **why);

u32 kpack_adler(const u8 *p, u32 n);
/* (kpackz) A stored pack's unpacked size (its zhead's raw, a deflated one's), 0 if stored isn't one. */
u32 kpack_raw_size(const u8 *stored, u32 len);
/* ... unpacked into out (room bytes, kpack_raw_size's at least), with state (inflate_state_size() bytes) and a 32 KB
   window of the caller's: 0, or -1 with *why ("bad-zhead", "bad-deflate", "bad-raw"). */
int kpack_unpack(const u8 *stored, u32 len, u8 *out, u32 room, void *state, u8 *window, const char **why);
/* The pack checked whole: its header, its sum, every entry within it and each object's own sum. 0, or -1 with *why. */
int kpack_check(const u8 *pack, u32 len, const char **why);
/* Entry i of a checked pack (i below its count). */
const struct kpack_entry *kpack_entry(const u8 *pack, u32 i);

#endif
