/* A GLOS shared library's file (GUI.SHL, the toolkit's) and the window it is mapped in: docs/v1/shared-toolkit-plan.md
 * 2.1 and 3.2.
 *
 * The file is made at build time (tools/mkshlib.py) from a link at GLOS_MOD_AT and read by the kernel
 * (kernel/dpmi/shlib.c, MODULES' MAP). Little-endian, as everything GLOS runs on:
 *
 *   offset 0   "GLOSSL1\n"
 *          8   its name, 8 bytes, NUL-padded, in capitals ("GUI"; an 8-letter name fills them)
 *          16  major, minor: two 16-bit words
 *          20  at: the segment offset it was linked for, GLOS_MOD_AT
 *          24  code: the read-only part's bytes (its exports, the jump table, code and constants)
 *          28  data: the read-write part's initialised bytes
 *          32  bss: its zeroed bytes after them
 *          36  exports (slots), imports
 *          44  stamp: the build's, which copy this is
 *          48  crc: CRC-32 (IEEE, zlib's) of everything after the header
 *          52  three words, 0
 *          64  the code, then the initialised data: the file is exactly 64 + code + data bytes
 *
 * Mapped at the caller's CS base plus GLOS_MOD_AT: the read-only part from GLOS_MOD_AT, shared by every program
 * mapping the same copy; the read-write part from GLOS_MOD_DATA_AT, each program's own. Each part has 2 MB.
 *
 * Plain types only: the kernel (gcc -m32, freestanding), DJGPP and the host's tests include this. */
#ifndef GLOS_SHLIB_H
#define GLOS_SHLIB_H

#define GLOS_MOD_AT        0x7F400000u   /* the window's segment offset: code from here (api.h's MODULES repeats it) */
#define GLOS_MOD_PART      0x00200000u   /* each part's room: 2 MB */
#define GLOS_MOD_DATA_AT   (GLOS_MOD_AT + GLOS_MOD_PART)   /* the read-write part's segment offset */
#define GLOS_MOD_SIZE      (2u * GLOS_MOD_PART)            /* the window: 4 MB, below the windows' pixels */

#define GLOS_SHL_MAGIC     "GLOSSL1\n"   /* 8 bytes, no NUL */
#define GLOS_SHL_MAGIC_LEN 8
#define GLOS_SHL_NAME_LEN  8
#define GLOS_SHL_HEADER    64            /* the header's bytes; the payload starts here */

struct glos_shl_header {
    char magic[GLOS_SHL_MAGIC_LEN];      /* 0: GLOS_SHL_MAGIC */
    char name[GLOS_SHL_NAME_LEN];        /* 8: NUL-padded */
    unsigned short major;                /* 16 */
    unsigned short minor;                /* 18 */
    unsigned at;                         /* 20: GLOS_MOD_AT */
    unsigned code;                       /* 24: bytes, at most GLOS_MOD_PART */
    unsigned data;                       /* 28: bytes; data + bss at most GLOS_MOD_PART */
    unsigned bss;                        /* 32 */
    unsigned exports;                    /* 36: the jump table's slots */
    unsigned imports;                    /* 40: the import table's entries */
    unsigned stamp;                      /* 44 */
    unsigned crc;                        /* 48 */
    unsigned spare[3];                   /* 52: 0 */
} __attribute__((packed));

_Static_assert(sizeof(struct glos_shl_header) == GLOS_SHL_HEADER, "GUI.SHL's header is 64 bytes");
_Static_assert(__builtin_offsetof(struct glos_shl_header, name) == 8, "shl name at 8");
_Static_assert(__builtin_offsetof(struct glos_shl_header, major) == 16, "shl major at 16");
_Static_assert(__builtin_offsetof(struct glos_shl_header, minor) == 18, "shl minor at 18");
_Static_assert(__builtin_offsetof(struct glos_shl_header, at) == 20, "shl at at 20");
_Static_assert(__builtin_offsetof(struct glos_shl_header, code) == 24, "shl code at 24");
_Static_assert(__builtin_offsetof(struct glos_shl_header, data) == 28, "shl data at 28");
_Static_assert(__builtin_offsetof(struct glos_shl_header, bss) == 32, "shl bss at 32");
_Static_assert(__builtin_offsetof(struct glos_shl_header, exports) == 36, "shl exports at 36");
_Static_assert(__builtin_offsetof(struct glos_shl_header, imports) == 40, "shl imports at 40");
_Static_assert(__builtin_offsetof(struct glos_shl_header, stamp) == 44, "shl stamp at 44");
_Static_assert(__builtin_offsetof(struct glos_shl_header, crc) == 48, "shl crc at 48");

/* The header of a file of `bytes` bytes, as the kernel takes it (kernel/dpmi/shlib.c; tests/host/shlib_test.c):
   0 if it can be mapped, its CRC aside (checked as the payload is read), or a word for why not. The name and the
   version are the caller's to compare. */
static inline const char *glos_shl_check(const struct glos_shl_header *h, unsigned bytes)
{
    unsigned i;

    for (i = 0; i < GLOS_SHL_MAGIC_LEN; i++)
        if (h->magic[i] != GLOS_SHL_MAGIC[i])
            return "magic";
    if (h->at != GLOS_MOD_AT)
        return "at";
    if (!h->code || h->code > GLOS_MOD_PART)
        return "code";
    if (h->data > GLOS_MOD_PART || h->bss > GLOS_MOD_PART - h->data)
        return "data";
    if (bytes < GLOS_SHL_HEADER || bytes - GLOS_SHL_HEADER != h->code + h->data)
        return "size";
    return 0;
}

#endif
